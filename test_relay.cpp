#include "relay.hpp"
#include <thread>
using namespace session;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while(false)
int main() {
    auto ip="127.0.0.1";
    Relay r(ip,0,123);
    auto now=Clock::now();
    Peer a(ip,0,123,10,ip,r.port()), b(ip,0,123,20,ip,r.port());
    Peer wrong(ip,0,124,30,ip,r.port()), third(ip,0,123,40,ip,r.port());
    Pose p{1,2,3,4}, q{5,6,7,8};
    for(int i=0;i<80;++i) {
        wrong.tick(p,now);
        a.tick(p,now);
        b.tick(q,now);
        if(i>20) third.tick(q,now);
        r.tick(now);
        now+=40ms;
        std::this_thread::sleep_for(1ms);
    }
    CHECK(r.count()==2 && a.remote_pose()==q && b.remote_pose()==p);
    CHECK(third.state()==State::joining && wrong.state()==State::joining);
    a.disconnect();
    for(int i=0;i<20;++i) {
        r.tick(now);
        b.tick(q,now);
        std::this_thread::sleep_for(1ms);
    }
    CHECK(r.count()==0 && b.state()==State::closed && !b.remote_pose());
    third.tick(p,now+500ms);
    std::this_thread::sleep_for(10ms);
    r.tick(now+500ms);
    CHECK(r.count()==1);
    r.tick(now+6s);
    CHECK(r.count()==0);
}
