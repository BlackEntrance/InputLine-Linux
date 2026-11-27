// inputline-linux: native Linux client for InputLine.
//
// Streams Steam Controller BLE HID reports to inputline-host
// and forwards supported haptic output reports to the physical controller.

#include "log.h"
#include "net.h"
#include "inputline/link_client.h"
#include "inputline/triton.h"
#include <fcntl.h>
#include <linux/hidraw.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <filesystem>
#include <unistd.h>
#include <cerrno>
#include <cstring>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <vector>

using namespace inputline;
using Clock = std::chrono::steady_clock;

namespace {

  std::atomic<bool> g_quit {false};

  void on_signal(int) {
    g_quit = true;
  }

  void random_fill(std::uint8_t *out, std::size_t length) {
    std::random_device device;
    for (std::size_t i = 0; i < length; ++i) {
      out[i] = static_cast<std::uint8_t>(device());
    }
  }

  std::uint64_t wall_clock_us() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                        std::chrono::system_clock::now().time_since_epoch()
    )
                                        .count());
  }

  std::uint64_t random_nonce() {
    std::uint8_t bytes[8];
    random_fill(bytes, sizeof(bytes));
    std::uint64_t value = 0;
    for (auto b : bytes) {
      value = (value << 8) | b;
    }
    return value;
  }

  struct Options {
    std::string command = "run";
    std::string host = "127.0.0.1";
    std::uint16_t port = link::kDefaultPort;
    std::string state = "inputline-linux.pairing";
    std::string pin;
    std::string device;
    int seconds = 30;
  };


  bool save_pairing(const std::string &path,
                    const link::Pairing &pairing) {
    std::string temporary = path + ".tmp.XXXXXX";
    const int fd = ::mkstemp(temporary.data());

    if (fd < 0) {
      return false;
    }

    char id[9];
    std::snprintf(id, sizeof(id), "%08x", pairing.client_id);

    const std::string data =
        std::string(id) + " " +
        link::to_hex(pairing.key.data(), pairing.key.size()) + "\n";

    bool ok = ::fchmod(fd, S_IRUSR | S_IWUSR) == 0;
    std::size_t offset = 0;

    while (ok && offset < data.size()) {
      const auto n = ::write(
          fd, data.data() + offset, data.size() - offset);

      if (n < 0 && errno == EINTR) {
        continue;
      }

      if (n <= 0) {
        ok = false;
        break;
      }

      offset += static_cast<std::size_t>(n);
    }

    if (ok && ::fsync(fd) != 0) {
      ok = false;
    }

    if (::close(fd) != 0) {
      ok = false;
    }

    if (ok) {
      ok = ::rename(temporary.c_str(), path.c_str()) == 0;
    }

    if (!ok) {
      ::unlink(temporary.c_str());
    }

    return ok;
  }

  bool load_pairing(const std::string &path, link::Pairing &pairing) {
    std::ifstream file(path);
    std::string id, key;
    if (!(file >> id >> key)) {
      return false;
    }
    const auto parsed = link::key_from_hex(key);
    if (!parsed) {
      return false;
    }
    pairing.client_id = static_cast<std::uint32_t>(std::strtoul(id.c_str(), nullptr, 16));
    pairing.key = *parsed;
    return pairing.client_id != 0;
  }

  struct Link {
    net::Socket socket = net::kInvalidSocket;
    net::Endpoint host;

    bool open(const Options &options) {
      if (!net::resolve(options.host, options.port, host)) {
        std::fprintf(stderr, "cannot resolve %s\n", options.host.c_str());
        return false;
      }
      const bool v6 = host.address.ss_family == AF_INET6;
      socket = net::udp_bind(v6 ? "::" : "0.0.0.0", 0);
      return socket != net::kInvalidSocket;
    }

    void send(const std::vector<std::uint8_t> &datagram) const {
      if (!datagram.empty()) {
        net::udp_send(socket, datagram.data(), datagram.size(), host);
      }
    }

    int receive(std::uint8_t *buffer, std::size_t capacity, int timeout_ms) const {
      net::Endpoint from;
      return net::udp_recv(socket, buffer, capacity, from, timeout_ms);
    }

    ~Link() {
      net::close(socket);
    }
  };

  int probe(const Options &options) {
    Link link;
    if (!link.open(options)) {
      return 1;
    }
    const auto nonce = random_nonce();
    link.send(link::ClientSession::make_probe(nonce));
    std::uint8_t buffer[link::kMaxDatagram];
    const int received = link.receive(buffer, sizeof(buffer), 1000);
    const auto reply = received > 0 ? link::ClientSession::parse_probe_reply(buffer, static_cast<std::size_t>(received), nonce) : std::nullopt;
    if (!reply) {
      std::printf("No inputline-host answered at %s:%u\n", options.host.c_str(), options.port);
      return 1;
    }
    std::printf("Found '%s' (InputLine %s, protocol %d-%d)%s\n", reply->host_name.c_str(),
                reply->software_version.empty() ? "?" : reply->software_version.c_str(), reply->min_version, reply->max_version,
                reply->pairing_open ? ", pairing open" : "");
    switch (link::check_compatibility(*reply)) {
      case link::Compatibility::kUpdateHost:
        std::printf("It is older than this tool: update inputline-host.\n");
        return 1;
      case link::Compatibility::kUpdateClient:
        std::printf("It is newer than this tool: update inputline-linux.\n");
        return 1;
      case link::Compatibility::kCompatible:
        break;
    }
    return 0;
  }

  int pair(const Options &options) {
    Link link;
    if (!link.open(options)) {
      return 1;
    }
    std::uint8_t buffer[link::kMaxDatagram];

    // Ask the host to open pairing; it shows a code on its screen.
    auto pairing = link::ClientSession::begin_pairing(random_fill);
    std::optional<link::ProbeReply> opened;
    for (int attempt = 0; attempt < 5 && !g_quit && !(opened && opened->pairing_open); ++attempt) {
      link.send(link::ClientSession::make_pair_start(pairing, "inputline-linux"));
      const int received = link.receive(buffer, sizeof(buffer), 1000);
      if (received > 0) {
        opened = link::ClientSession::parse_probe_reply(buffer, static_cast<std::size_t>(received), pairing.nonce);
      }
    }
    if (!opened) {
      std::printf("No inputline-host answered at %s:%u\n", options.host.c_str(), options.port);
      return 1;
    }
    if (!opened->pairing_open) {
      std::printf("'%s' is not accepting new devices right now. Run 'inputline-host pair' on it.\n", opened->host_name.c_str());
      return 1;
    }

    std::string pin = options.pin;
    if (pin.empty()) {
      std::printf("Type the code '%s' shows: ", opened->host_name.c_str());
      std::fflush(stdout);
      if (!std::getline(std::cin, pin)) {
        return 1;
      }
    }

    if (link::check_compatibility(*opened) != link::Compatibility::kCompatible) {
      std::printf("'%s' runs an incompatible InputLine (%s): update one of them.\n", opened->host_name.c_str(), opened->software_version.c_str());
      return 1;
    }
    if (!link::ClientSession::enter_pin(pairing, opened->pairing_public_key, pin, "inputline-linux")) {
      std::printf("'%s' sent an invalid pairing key.\n", opened->host_name.c_str());
      return 1;
    }
    const auto request = link::ClientSession::make_pair_request(pairing, "inputline-linux");
    const auto deadline = Clock::now() + std::chrono::seconds(30);
    while (!g_quit && Clock::now() < deadline) {
      link.send(request);
      const int received = link.receive(buffer, sizeof(buffer), 1000);
      if (received <= 0) {
        continue;
      }
      const auto result = link::ClientSession::parse_pair_result(buffer, static_cast<std::size_t>(received), pairing);
      if (!result) {
        continue;
      }
      if (!*result) {
        std::printf("The host rejected the code.\n");
        return 1;
      }
      if (!save_pairing(options.state, pairing.pairing())) {
        std::fprintf(stderr, "paired, but could not write %s\n", options.state.c_str());
        return 1;
      }
      std::printf("Paired. Saved to %s\n", options.state.c_str());
      return 0;
    }
    std::printf("Timed out waiting for the host.\n");
    return 1;
  }


  bool is_steam_controller(int fd) {
    hidraw_devinfo info {};
    return ::ioctl(fd, HIDIOCGRAWINFO, &info) == 0 &&
           info.bustype == BUS_BLUETOOTH &&
           static_cast<std::uint16_t>(info.vendor) == 0x28de &&
           static_cast<std::uint16_t>(info.product) == 0x1303;
  }

  int open_controller(const std::string &requested) {
    if (!requested.empty()) {
      const int fd = ::open(
          requested.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);

      if (fd < 0) {
        std::perror(requested.c_str());
        return -1;
      }

      if (!is_steam_controller(fd)) {
        std::fprintf(stderr,
            "%s is not a supported Steam Controller BLE device\n",
            requested.c_str());
        ::close(fd);
        return -1;
      }

      return fd;
    }

    std::error_code ec;
    std::vector<std::string> paths;

    for (const auto &entry :
         std::filesystem::directory_iterator("/dev", ec)) {
      if (entry.path().filename().string().rfind("hidraw", 0) == 0) {
        paths.push_back(entry.path().string());
      }
    }

    std::sort(paths.begin(), paths.end());

    for (const auto &path : paths) {
      const int fd = ::open(
          path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);

      if (fd < 0) {
        continue;
      }

      if (is_steam_controller(fd)) {
        std::printf("Steam Controller found: %s\n", path.c_str());
        return fd;
      }

      ::close(fd);
    }

    std::fprintf(stderr,
        "No accessible Steam Controller BLE device found. "
        "Check Bluetooth connection and HID permissions.\n");

    return -1;
  }

  int run(const Options &options) {
    link::Pairing pairing;
    if (!load_pairing(options.state, pairing)) {
      std::fprintf(stderr, "no pairing in %s: run 'inputline-linux pair' first\n", options.state.c_str());
      return 1;
    }
    Link link;
    if (!link.open(options)) {
      return 1;
    }
    link::ClientSession session(pairing, "inputline-linux", random_fill);
    std::uint8_t buffer[link::kMaxDatagram];

    // Hello until acknowledged.
    for (int attempt = 0; attempt < 10 && !session.established() && !g_quit; ++attempt) {
      link.send(session.make_hello(wall_clock_us()));
      const int received = link.receive(buffer, sizeof(buffer), 500);
      if (received > 0) {
        session.handle(buffer, static_cast<std::size_t>(received));
      }
    }
    if (!session.established()) {
      std::printf("No answer from %s:%u (is inputline-host running and paired with this client?)\n", options.host.c_str(), options.port);
      return 1;
    }
    std::printf("Connected. Streaming native Steam Controller for %d s...\n", options.seconds);

    link::Attach attach;
    link.send(session.make_attach(attach));

    const int hid = open_controller(options.device);

    if (hid < 0) {
      std::fprintf(stderr, "Cannot open Steam Controller\n");
      link.send(session.make_detach(0));
      link.send(session.make_bye());
      return 1;
    }

    std::printf("Steam Controller HID opened\n");
    std::uint8_t raw[256];
    std::vector<std::uint8_t> previous;
    const auto start = Clock::now();
    auto next_ping = start;
    auto last_pong = start;
    std::uint64_t frames = 0, outputs = 0;
    bool attached = false;
    bool failed = false;
    double last_rtt_ms = -1;

    while (!g_quit && (options.seconds == 0 || Clock::now() - start < std::chrono::seconds(options.seconds))) {
      const auto now = Clock::now();

      if (now - last_pong > std::chrono::seconds(4)) {
        std::fprintf(stderr,
            "WATCHDOG: Host connection lost\n");
        failed = true;
        break;
      }
      const auto n = ::read(hid, raw, sizeof(raw));

      if (n > 0) {
        const auto length = static_cast<std::size_t>(n);

        if ((raw[0] == 0x45 || raw[0] == 0x47)
            && length == kBleStateReportSize) {

          link.send(session.make_input_bundle(
              0,
              static_cast<std::uint32_t>(frames + 1),
              raw,
              length,
              previous.empty() ? nullptr : previous.data(),
              previous.size()
          ));

          previous.assign(raw, raw + length);
          ++frames;

        } else if (raw[0] == 0x43 && length <= 64) {
          link.send(session.make_input(0, raw, length));
        }

      } else if (n < 0 && errno != EAGAIN
                 && errno != EWOULDBLOCK
                 && errno != EINTR) {
        std::perror("HID read failed");
        failed = true;
        break;
      }

      if (now >= next_ping) {
        link.send(session.make_ping(wall_clock_us()));
        next_ping = now + std::chrono::seconds(1);
      }

      const auto wait = 1;
      const int received = link.receive(buffer, sizeof(buffer), static_cast<int>(std::max<long long>(0, wait)));
      if (received <= 0) {
        continue;
      }
      const auto event = session.handle(buffer, static_cast<std::size_t>(received));
      if (!event) {
        continue;
      }
      switch (event->type) {
        case link::ClientSession::EventType::kAttachAck:
          attached = event->attach_ack.status == link::AttachStatus::kOk;
          std::printf("Controller %s\n", attached ? "attached" : "attach failed");
          std::fflush(stdout);
          break;
        case link::ClientSession::EventType::kNeedAttach:
          link.send(session.make_attach(attach));
          break;
        case link::ClientSession::EventType::kPong:
          last_pong = Clock::now();
          last_rtt_ms = static_cast<double>(wall_clock_us() - event->pong.client_time_us) / 1000.0;
          std::printf("frames %llu  outputs %llu  rtt %.2f ms\n", static_cast<unsigned long long>(frames), static_cast<unsigned long long>(outputs), last_rtt_ms);
          std::fflush(stdout);
          break;
        case link::ClientSession::EventType::kHidOutput:
          if (event->output.controller == 0 &&
              event->output.kind == link::OutputKind::kOutputReport) {

            const auto &r = event->output.report;

            if (!r.empty() && r.size() <= 64 &&
                r[0] >= 0x80 && r[0] <= 0x89) {

              const auto written = ::write(
                  hid, r.data(), r.size()
              );

              if (written < 0) {
                std::perror("Haptic write failed");
              } else if (
                  static_cast<std::size_t>(written) != r.size()
              ) {
                std::fprintf(stderr, "Short HID write\n");
              }
            }
          }

          if (++outputs <= 20 && !event->output.report.empty()) {
            const auto &report = event->output.report;
            std::printf("host sent %s 0x%02x%s\n",
                        event->output.kind == link::OutputKind::kOutputReport ? "output report" : "setting",
                        event->output.kind == link::OutputKind::kOutputReport ? report[0] : (report.size() > 1 ? report[1] : 0),
                        event->output.kind == link::OutputKind::kOutputReport ? "" : " (feature)");
            std::fflush(stdout);
          }
          break;
        case link::ClientSession::EventType::kHelloAck:
          break;
      }
    }

    link.send(session.make_detach(0));
    link.send(session.make_bye());
    ::close(hid);
    std::printf("Done: %llu frames sent, %llu outputs received, attached=%s\n", static_cast<unsigned long long>(frames),
                static_cast<unsigned long long>(outputs), attached ? "yes" : "no");
    return attached && !failed ? 0 : 1;
  }

  void usage() {
    std::printf(
      "Usage: inputline-linux [--host H] [--port N] [--state FILE] [--pin CODE] [--device PATH] <probe|pair|run [seconds]>\n"
      "  probe   Check that inputline-host is reachable\n"
      "  pair    Pair with inputline-host (type the code it shows, or pass --pin)\n"
      "  run     Stream a native Steam Controller (0 = unlimited, default 30 s)\n"
    );
  }

}  // namespace

int main(int argc, char **argv) {
  Options options;
  bool have_command = false;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if ((arg == "--host" || arg == "--port" || arg == "--state" || arg == "--pin" || arg == "--device") && i + 1 < argc) {
      const std::string value = argv[++i];
      if (arg == "--host") {
        options.host = value;
      } else if (arg == "--port") {
        options.port = static_cast<std::uint16_t>(std::atoi(value.c_str()));
      } else if (arg == "--state") {
        options.state = value;
      } else if (arg == "--device") {
        options.device = value;
      } else {
        options.pin = value;
      }
    } else if (arg == "--help" || arg == "-h") {
      usage();
      return 0;
    } else if (!have_command) {
      options.command = arg;
      have_command = true;
    } else {
      options.seconds = std::atoi(arg.c_str());
    }
  }

  log::set_level(log::Level::kWarning);
  net::startup();
  std::signal(SIGINT, on_signal);
  std::signal(SIGTERM, on_signal);

  if (options.command == "probe") {
    return probe(options);
  }
  if (options.command == "pair") {
    return pair(options);
  }
  if (options.command == "run") {
    return run(options);
  }
  usage();
  return 2;
}
