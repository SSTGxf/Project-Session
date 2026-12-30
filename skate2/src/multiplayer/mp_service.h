// Skate 2 multiplayer service: a dedicated network thread that owns a
// session::Peer, exchanges encrypted poses with one remote peer, and logs
// connection lifecycle events. Configured entirely through cvars so two game
// instances can be launched for a local test without any UI:
//
//   skate2.exe --skate2_mp_mode=host --skate2_mp_room=777 --skate2_mp_key=localtest
//   skate2.exe --skate2_mp_mode=join --skate2_mp_peer=127.0.0.1 \
//              --skate2_mp_room=777 --skate2_mp_key=localtest
//
// The local pose is a synthetic orbit until a guest-side hook provides the
// real skater transform; SetLocalPose() is the injection point for that hook
// (the vblank mid-assembly hook at 0x8232D4E8 is the intended sampling site).
// Remote poses are readable via RemotePose() for rendering integration.
#pragma once

#include "session_net.h"

#include <array>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace mp {

enum class ServiceStatus {
  kDisabled,
  kStarting,
  kHostWaiting,   // hosting; no remote peer yet
  kJoining,       // joiner retrying hello
  kConnected,
  kTimedOut,
  kClosed,
  kError,
};

class MultiplayerService {
 public:
  static MultiplayerService& Instance();

  // Reads cvars and starts the network thread when mode is host or join.
  // Safe to call once from app setup after logging is initialized.
  void Start();
  void Stop();

  ServiceStatus status() const { return status_.load(std::memory_order_relaxed); }
  // Latest remote pose, valid only while connected.
  bool RemotePose(Pose& out) const;
  // Injection point for the real local skater pose (guest-thread caller).
  void SetLocalPose(const Pose& pose);

  uint32_t room() const { return room_; }
  uint16_t port() const { return port_; }

 private:
  MultiplayerService() = default;
  ~MultiplayerService();
  MultiplayerService(const MultiplayerService&) = delete;
  MultiplayerService& operator=(const MultiplayerService&) = delete;

  void Run();

  std::thread thread_;
  std::mutex mutex_;
  bool running_ = false;
  bool joined_ = false;
  std::atomic<ServiceStatus> status_{ServiceStatus::kDisabled};
  std::atomic<Pose> local_pose_{Pose{0, 0, 0, 0}};
  std::atomic<bool> remote_valid_{false};
  std::atomic<Pose> remote_pose_{Pose{0, 0, 0, 0}};
  uint32_t room_ = 0;
  uint16_t port_ = 0;
  std::string mode_, peer_, key_;
  uint32_t local_id_ = 0;
};

}  // namespace mp