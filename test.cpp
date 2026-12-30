#include "session.hpp"
#include <thread>
#include <iostream>
using namespace session;
#define CHECK(x) if (!(x)) throw std::runtime_error(#x)
int main() {
    const char* ip = "127.0.0.1";
    auto now = Clock::now();
    Pose a{1,2,3,0.2f}, b{-4,5,6,-1};
    Peer h(ip,0,123,1);
    Peer wrong(ip,0,124,2,ip,h.port());
    Peer same(ip,0,123,1,ip,h.port());
    wrong.tick(b,now);
    same.tick(b,now);
    h.tick(a,now);
    CHECK(h.state()==State::waiting);
    Peer c(ip,0,123,2,ip,h.port());
    Peer third(ip,0,123,3,ip,h.port());
    for (int i=0;i<60;++i) {
        now+=40ms;
        c.tick(b,now);
        h.tick(a,now);
        if (i>20) third.tick(a,now);
        std::this_thread::sleep_for(1ms);
    }
    CHECK(h.remote_pose()==b && c.remote_pose()==a);
    CHECK(third.state()==State::joining);
    c.tick({NAN,1,2,3},now+50ms);
    h.tick(a,now+100ms);
    CHECK(h.remote_pose()==b);
    c.disconnect();
    for(int i=0;i<30;++i) {
        std::this_thread::sleep_for(1ms);
        h.tick(a,now+150ms);
    }
    CHECK(h.state()==State::closed && !h.remote_pose());
    third.tick(b,now+6s);
    CHECK(third.state()==State::timed_out);
    std::cout<<"PASS: room, identity, bidirectional poses, third peer, NaN, leave, timeout\n";
}
