#include <string_view>
#include "relay.hpp"
#include <iostream>
#include <thread>
#include <charconv>
using namespace session;

int main(int argc,char** argv) try {
    if (argc!=1 && argc!=3 && argc!=4)
        throw std::invalid_argument("Usage: SessionServer [local-ip room [probe-id]]");
    auto number=[](const char* arg) {
        uint32_t value{};
        auto end=arg+std::char_traits<char>::length(arg);
        auto result=std::from_chars(arg,end,value);
        if (result.ec!=std::errc{} || result.ptr!=end || !value || value==UINT32_MAX)
            throw std::invalid_argument("Use a positive decimal room or ID below 4294967295");
        return value;
    };
    auto ip=argc==1?"127.0.0.1":argv[1];
    auto room=argc==1?12345u:number(argv[2]);
    if (argc==4) {
        if (std::string_view(ip)!="127.0.0.1") throw std::invalid_argument("Probe is loopback only");
        auto id=number(argv[3]);
        Peer client("127.0.0.1",0,room,id,ip,27020);
        auto start=Clock::now();
        int ticks=0;
        while (Clock::now()-start<4s) {
            client.tick({float(id),2,3,4});
            if (auto p=client.remote_pose(); p && ++ticks >= 20) {
                std::cout<<"Received test pose from "<<(*p)[0]<<std::endl;
                return 0;
            }
            std::this_thread::sleep_for(10ms);
        }
        throw std::runtime_error("No remote pose received");
    }
    Relay relay(ip,27020,room);
    std::cout<<"Trusted test only. UDP "<<ip<<":"<<relay.port()<<std::endl;
    int last=-1;
    for (;;) {
        relay.tick();
        if (last!=relay.count()) {
            last=relay.count();
            std::cout<<last<<"/2 test clients"<<std::endl;
        }
        std::this_thread::sleep_for(std::chrono::microseconds(16667));
    }
} catch (const std::exception& e) {
    std::cerr<<e.what()<<std::endl;
    return 1;
}
