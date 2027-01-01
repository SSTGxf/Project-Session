#include "mp_service.h"

#include <rex/cvar.h>
#include <rex/logging.h>

#include <chrono>
#include <cmath>
#include <exception>

// Bridge into rexruntime.dll's session/Live state (implemented in
// tools/rexglue-sdk-source/src/kernel/xam/xam_net.cpp). The runtime exports
// these via WINDOWS_EXPORT_ALL_SYMBOLS; declaring them here avoids a header
// dependency. Calling rex_mp_set_online(1) makes the game's network checks
// report an online connection so the Xbox Live / multiplayer menus enable.
// rex_mp_session_tick() drives the SDK-side session-object telemetry and
// force-bytes (Skate 3 netcode-revival pattern); it rate-limits internally.
extern "C" {
void rex_mp_set_online(int);
void rex_mp_set_peer(int, uint32_t);
void rex_mp_session_tick();
}

REXCVAR_DEFINE_STRING(skate2_mp_mode, "off", "Skate 2",
    "Multiplayer session mode: off, host, or join. Host listens on "
    "skate2_mp_port; join connects to skate2_mp_peer. Both peers must use "
    "the same room and key. Restart required.")
    .allowed({"off", "host", "join"})
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_UINT32(skate2_mp_room, 4541, "Skate 2",
    "Multiplayer room code. Both peers must match.")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_UINT32(skate2_mp_port, 27020, "Skate 2",
    "UDP port for the multiplayer session. The host binds this port; a "
    "joiner binds an ephemeral port. 0 on the host picks an ephemeral port.")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_STRING(skate2_mp_key, "skate2", "Skate 2",
    "Shared passphrase for session authentication and encryption. Packets "
    "from peers with a different key or room are dropped.")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_STRING(skate2_mp_peer, "127.0.0.1", "Skate 2",
    "Host IPv4 address to join when skate2_mp_mode=join.")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_UINT32(skate2_mp_id, 0, "Skate 2",
    "Local player id within the room. 0 auto-assigns (host 1, joiner 2). "
    "Must be unique among peers in the room.")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

namespace mp {

MultiplayerService& MultiplayerService::Instance() {
  static MultiplayerService instance;
  return instance;
}

MultiplayerService::~MultiplayerService() { Stop(); }

void MultiplayerService::Start() {
  mode_ = rex::cvar::GetFlagByName("skate2_mp_mode");
  if (mode_ == "off") {
    status_.store(ServiceStatus::kDisabled, std::memory_order_relaxed);
    return;
  }
  room_ = rex::cvar::Query<uint32_t>("skate2_mp_room");
  const uint32_t port = rex::cvar::Query<uint32_t>("skate2_mp_port");
  key_ = rex::cvar::GetFlagByName("skate2_mp_key");
  peer_ = rex::cvar::GetFlagByName("skate2_mp_peer");
  uint32_t id = rex::cvar::Query<uint32_t>("skate2_mp_id");
  local_id_ = id ? id : (mode_ == "host" ? 1u : 2u);
  port_ = uint16_t(port);

  REXLOG_INFO("Multiplayer starting: mode={} room={} port={} peer={} key_len={} id={}",
              mode_, room_, port_, peer_, key_.size(), local_id_);

  running_ = true;
  joined_ = true;
  status_.store(ServiceStatus::kStarting, std::memory_order_relaxed);
  // Tell the runtime we have a live session so the game reports "online".
  rex_mp_set_online(1);
  try {
    thread_ = std::thread([this] { Run(); });
  } catch (const std::exception& e) {
    REXLOG_ERROR("Multiplayer thread failed to start: {}", e.what());
    running_ = false;
    joined_ = false;
    status_.store(ServiceStatus::kError, std::memory_order_relaxed);
    rex_mp_set_online(0);
  }
}

void MultiplayerService::Stop() {
  if (!joined_) return;
  running_ = false;
  if (thread_.joinable()) thread_.join();
  joined_ = false;
}

void MultiplayerService::Run() {
  Peer::Config config;
  // skate2_mp_port names the session port: the host binds it, and the joiner
  // targets it on the host machine while binding its own ephemeral port.
  config.bind_ip = "0.0.0.0";
  config.port = mode_ == "host" ? port_ : 0;
  config.room = room_;
  config.local_id = local_id_;
  config.passphrase = key_;
  if (mode_ == "join") {
    config.destination = peer_.c_str();
    config.target_port = port_;
  }

  std::unique_ptr<Peer> peer;
  try {
    peer = std::make_unique<Peer>(config);
  } catch (const std::exception& e) {
    REXLOG_ERROR("Multiplayer peer setup failed: {}", e.what());
    status_.store(ServiceStatus::kError, std::memory_order_relaxed);
    rex_mp_set_online(0);
    return;
  }
  REXLOG_INFO("Multiplayer peer bound to local UDP port {}", peer->port());
  if (mode_ == "host") {
    status_.store(ServiceStatus::kHostWaiting, std::memory_order_relaxed);
    REXLOG_INFO("Multiplayer hosting room {} on UDP port {} (id {}); waiting for a joiner...",
                room_, port_, local_id_);
  } else {
    status_.store(ServiceStatus::kJoining, std::memory_order_relaxed);
    REXLOG_INFO("Multiplayer joining room {} at {}:{} (id {}); retrying every 250 ms...",
                room_, peer_, port_, local_id_);
  }

  State last_state = peer->state();
  const auto start = Clock::now();
  auto last_pose_log = start;
  Pose local{};
  while (running_) {
    try {
      // Synthetic orbit until a guest-side hook provides the real skater
      // transform via SetLocalPose().
      const double t =
          std::chrono::duration<double>(Clock::now() - start).count();
      // Synthetic orbit until a guest-side hook provides the real skater
      // transform. An injected pose (SetLocalPose) takes precedence.
      local = {float(std::cos(t * 0.5) * 10.0f), 0.0f, float(std::sin(t * 0.5) * 10.0f),
               float(t * 0.5)};
      const Pose slot = local_pose_.load(std::memory_order_relaxed);
      if (slot[0] != 0.0f || slot[1] != 0.0f || slot[2] != 0.0f || slot[3] != 0.0f)
        local = slot;

      peer->tick(local);

      // Session-object telemetry + force-bytes (no-op until the guest session
      // object exists; rate-limited inside the runtime).
      rex_mp_session_tick();

      const State current = peer->state();
      if (current != last_state) {
        switch (current) {
          case State::connected:
            status_.store(ServiceStatus::kConnected, std::memory_order_relaxed);
            rex_mp_set_peer(1, peer->remote_id());
            REXLOG_INFO("Multiplayer connected to peer id {} in room {}",
                        peer->remote_id(), room_);
            break;
          case State::timed_out:
            status_.store(ServiceStatus::kTimedOut, std::memory_order_relaxed);
            rex_mp_set_peer(0, 0);
            REXLOG_WARN("Multiplayer session timed out after 5 s without peer traffic.");
            break;
          case State::closed:
            status_.store(ServiceStatus::kClosed, std::memory_order_relaxed);
            rex_mp_set_peer(0, 0);
            REXLOG_INFO("Multiplayer session closed (peer left).");
            break;
          default:
            break;
        }
        last_state = current;
      }

      if (current == State::connected && Clock::now() - last_pose_log >= 2s) {
        last_pose_log = Clock::now();
        if (const auto remote = peer->remote_pose()) {
          remote_pose_ = *remote;
          remote_valid_.store(true, std::memory_order_relaxed);
          REXLOG_INFO("Multiplayer remote pose: x={:.2f} y={:.2f} z={:.2f} yaw={:.2f}",
                      (*remote)[0], (*remote)[1], (*remote)[2], (*remote)[3]);
        }
      }
      if (current == State::closed || current == State::timed_out) {
        // Stop the thread; a UI would offer rejoin later.
        break;
      }
    } catch (const std::exception& e) {
      REXLOG_ERROR("Multiplayer tick failed: {}", e.what());
      status_.store(ServiceStatus::kError, std::memory_order_relaxed);
      break;
    }
    std::this_thread::sleep_for(10ms);
  }
  rex_mp_set_peer(0, 0);
  rex_mp_set_online(0);
  REXLOG_INFO("Multiplayer thread exiting (status={}).", int(status_.load()));
}

bool MultiplayerService::RemotePose(Pose& out) const {
  if (status_.load(std::memory_order_relaxed) != ServiceStatus::kConnected) return false;
  if (!remote_valid_.load(std::memory_order_relaxed)) return false;
  out = remote_pose_.load(std::memory_order_relaxed);
  return true;
}

void MultiplayerService::SetLocalPose(const Pose& pose) {
  local_pose_.store(pose, std::memory_order_relaxed);
}

}  // namespace mp