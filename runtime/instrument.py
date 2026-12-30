"""Instrument a disposable SDK checkout. No changes to guest results."""
from pathlib import Path
import sys

root = Path(sys.argv[1]) / 'src/kernel/xam'
header = r'''
#include <chrono>
#include <fstream>
#include <mutex>
namespace project_session {
inline void record(const char* event, unsigned value = 0) noexcept {
  try {
    static std::mutex guard;
    std::lock_guard<std::mutex> lock(guard);
    static std::ofstream log("session-events.tsv", std::ios::app);
    static unsigned count = 0;
    if (log && count++ < 20000) {
      auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now().time_since_epoch()).count();
      log << ms << '\t' << event << '\t' << value << std::endl;
    }
  } catch (...) {}
}
}
'''
edits = {
    'xam_user.cpp': [
        ('return signin_state;', 'static thread_local uint32_t prev_state = 0xffffffffu; if (prev_state != signin_state) { prev_state = signin_state; project_session::record("signin", signin_state); }'),
        ('*handle_ptr = 0xCAFEDEAD;', 'project_session::record("create_handle");'),
        ('*obj_ptr = 0xDEADF00D;', 'project_session::record("lookup_handle");')],
    'apps/xgi_app.cpp': [
        ('// NOTE: buffer_length may be zero or valid.', 'project_session::record("xgi", message);'),
        ('uint32_t nonce_ptr = memory::load_and_swap<uint32_t>(buffer + 24);', 'project_session::record("create_public", num_slots_public); project_session::record("create_private", num_slots_private);'),
        ('REXKRNL_DEBUG("XGISessionDelete', 'project_session::record("delete");'),
        ('bool is_local = xuid_array_ptr == 0;', 'project_session::record(xuid_array_ptr ? "join_remote" : "join_local", user_count);')],
    'xam_net.cpp': [
        ('// Just return a loopback address atm.', 'project_session::record("title_address");')]
}
pending = {}
for name, changes in edits.items():
    path = root / name
    data = path.read_text(encoding='utf8')
    for anchor, hook in changes:
        if data.count(anchor) != 1 or 'namespace project_session' in data:
            raise SystemExit(f'Unexpected SDK source in {name}: {anchor}')
        data = data.replace(anchor, hook + '\n      ' + anchor)
    pending[path] = header + data
for path, data in pending.items():
    path.write_text(data, encoding='utf8')
