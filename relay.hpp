#pragma once
#include "session.hpp"
#include "registry.hpp"

namespace session {
// Trusted networks only. Both endpoints must be present before welcome.
class Relay {
    struct Seat {
        sockaddr_in address{};
        uint32_t id = 0, seq = 0;
        Time last{};
        bool matches(const sockaddr_in& src) const {
            return address.sin_addr.s_addr == src.sin_addr.s_addr &&
                   address.sin_port == src.sin_port;
        }
    };
    Peer socket_;
    Registry registry;
    Registry::Handle lobby{};
    Seat seats[2]{};
    void emit(int to, Kind type, const Pose& p = {}) {
        socket_.remote = seats[to].address;
        socket_.send(type,p);
    }
    void reset() {
        if (seats[1].id) {
            emit(0, leave);
            emit(1, leave);
        }
        registry.destroy(lobby);
        seats[0] = seats[1] = Seat{};
    }
    void receive(Packet packet, sockaddr_in src, Time now) {
        for (auto& w: packet) w = ntohl(w);
        auto id=packet[2], type=packet[3], seq=packet[4];
        if (packet[0]!=version || packet[1]!=socket_.room ||
            !id || id==socket_.local) return;
        int i=0;
        while (i<2 && seats[i].id && !seats[i].matches(src)) {
            if (seats[i].id==id) return;
            ++i;
        }
        if (i==2) return;
        Seat& s=seats[i];
        if (!s.id) {
            if (type!=hello) return;
            if (i==0) lobby=registry.create(id).value();
            else if (!registry.join(lobby,id)) return;
            s={src,id,seq,now};
        } else {
            if (s.id!=id || seq==s.seq || seq-s.seq>=0x80000000u) return;
            if (type==leave) { reset(); return; }
            if (type==pose && seats[1].id) {
                Pose p{};
                for (size_t j=0;j<p.size();++j) {
                    p[j]=std::bit_cast<float>(packet[5+j]);
                    if (!std::isfinite(p[j])) return;
                }
                emit(1-i,pose,p);
            } else if (type!=hello) return;
            s.seq=seq;
            s.last=now;
        }
        if (type==hello && seats[1].id) {
            emit(0,welcome);
            emit(1,welcome);
        }
    }
public:
    Relay(const char* ip, uint16_t port, uint32_t code)
        : socket_(ip,port,code,UINT32_MAX) {}
    uint16_t port() const { return socket_.port(); }
    int count() const { return seats[1].id ? 2 : seats[0].id ? 1 : 0; }
    void tick(Time now=Clock::now()) {
        for (auto& s:seats)
            if (s.id && now-s.last>=5s) { reset(); break; }
        for (int i=0;i<64;++i) {
            Packet packet{};
            sockaddr_in src{};
            Peer::Length length=sizeof(src);
            auto n=recvfrom(socket_.fd,reinterpret_cast<char*>(packet.data()),
                            sizeof(packet),0,reinterpret_cast<sockaddr*>(&src),&length);
            if (n<0) break;
            if (n==36) receive(packet,src,now);
        }
    }
};
}
