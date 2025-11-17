#include <chrono>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <random>
#include <string>
#include <vector>
#include "pjlib.h"
#include "pjnath/ice_strans.h"
#include "pjnath/stun_config.h"

class PjRuntime {
 public:
  PjRuntime() {
    pj_init();
    pj_caching_pool_init(&cp, &pj_pool_factory_default_policy, 0);
    pool = pj_pool_create(&cp.factory, const_cast<char*>("pjnath-demo"), 4096,
                          4096, nullptr);
    pj_timer_heap_create(pool, 1024, &timer_heap);
    pj_ioqueue_create(pool, 16, &ioqueue);
    pj_stun_config_init(&cfg, &cp.factory, 0, ioqueue, timer_heap);
  }

  ~PjRuntime() {
    if (ioqueue)
      pj_ioqueue_destroy(ioqueue);
    if (timer_heap)
      pj_timer_heap_destroy(timer_heap);
    if (pool)
      pj_pool_release(pool);
    pj_caching_pool_destroy(&cp);
    pj_shutdown();
  }

  pj_stun_config* getStunConfig() { return &cfg; }
  pj_ioqueue_t* getIoqueue() { return ioqueue; }
  pj_timer_heap_t* getTimerHeap() { return timer_heap; }

 private:
  pj_caching_pool cp{};
  pj_stun_config cfg;
  pj_ioqueue_t* ioqueue{nullptr};
  pj_timer_heap_t* timer_heap{nullptr};
  pj_pool_t* pool{nullptr};
};

class Peer {
 public:
  Peer(PjRuntime& r, pj_uint16_t bind_port, const char* name, bool controlling)
      : rt(r), name_(name), controlling_(controlling) {
    pj_ice_strans_cfg cfg;
    pj_ice_strans_cfg_default(&cfg);
    cfg.af = pj_AF_INET();
    pj_memcpy(&cfg.stun_cfg, rt.getStunConfig(), sizeof(pj_stun_config));
    cfg.opt.trickle = PJ_ICE_SESS_TRICKLE_FULL;
    cfg.stun_tp_cnt = 1;
    pj_ice_strans_stun_cfg_default(&cfg.stun_tp[0]);
    cfg.stun_tp[0].af = pj_AF_INET();
    pj_stun_sock_cfg_default(&cfg.stun_tp[0].cfg);
    pj_sockaddr_init(pj_AF_INET(), &cfg.stun_tp[0].cfg.bound_addr, nullptr,
                     bind_port);
    cfg.stun_tp[0].server = pj_str(const_cast<char*>("stun.l.google.com"));
    cfg.stun_tp[0].port = 19302;
    pj_ice_strans_cb cb;
    pj_bzero(&cb, sizeof(cb));
    cb.on_rx_data = &Peer::OnRxIce;
    cb.on_data_sent = &Peer::OnSentIce;
    cb.on_ice_complete = &Peer::OnIceComplete;
    cb.on_new_candidate = &Peer::OnNewCandidate;
    pj_ice_strans_create(name, &cfg, 1, this, &cb, &ice_);
    ufrag_ = randToken(8);
    pwd_ = randToken(24);
  }

  ~Peer() {
    if (ice_)
      pj_ice_strans_destroy(ice_);
  }

  void setOther(Peer* p) { other = p; }

  pj_status_t start() { return ice_ ? PJ_SUCCESS : PJ_EINVAL; }

  bool done() const { return finished; }

 private:
  static std::string randToken(size_t n) {
    static const char* a =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<int> dist(0, 61);
    std::string s;
    s.reserve(n);
    for (size_t i = 0; i < n; ++i)
      s.push_back(a[dist(gen)]);
    return s;
  }

  std::string formatSdpIce(pj_ice_strans* ice,
                           const std::vector<pj_ice_sess_cand>& cands) {
    pj_str_t loc_ufrag, loc_pwd;
    pj_ice_strans_get_ufrag_pwd(ice, &loc_ufrag, &loc_pwd, nullptr, nullptr);
    std::string s;
    s += "v=0\n";
    s += "o=- 0 0 IN IP4 0.0.0.0\n";
    s += "s=-\n";
    s += "t=0 0\n";
    s += "a=ice-ufrag:";
    s.append(loc_ufrag.ptr, loc_ufrag.slen);
    s += "\na=ice-pwd:";
    s.append(loc_pwd.ptr, loc_pwd.slen);
    s += "\n";
    s += "m=application 9 UDP/DTLS/SCTP 0\n";
    for (const auto& cand : cands) {
      char ip[64];
      pj_sockaddr_print(&cand.addr, ip, sizeof(ip), 0);
      s += "a=candidate:";
      s.append(cand.foundation.ptr, cand.foundation.slen);
      s += " ";
      s += std::to_string(cand.comp_id);
      s += " udp ";
      s += std::to_string(cand.prio);
      s += " ";
      s += ip;
      s += " ";
      pj_uint16_t port =
          pj_ntohs(((const pj_sockaddr_in*)&cand.addr)->sin_port);
      s += std::to_string(port);
      s += " typ ";
      switch (cand.type) {
        case PJ_ICE_CAND_TYPE_HOST:
          s += "host";
          break;
        case PJ_ICE_CAND_TYPE_SRFLX:
          s += "srflx";
          break;
        case PJ_ICE_CAND_TYPE_RELAYED:
          s += "relay";
          break;
        default:
          s += "unknown";
          break;
      }
      if (cand.type == PJ_ICE_CAND_TYPE_SRFLX) {
        char rip[64];
        pj_sockaddr_print(&cand.base_addr, rip, sizeof(rip), 0);
        pj_uint16_t rport =
            pj_ntohs(((const pj_sockaddr_in*)&cand.base_addr)->sin_port);
        s += " raddr ";
        s += rip;
        s += " rport ";
        s += std::to_string(rport);
      }
      s += "\n";
    }
    return s;
  }

  static void OnRxIce(pj_ice_strans* ice,
                      unsigned comp_id,
                      void* pkt,
                      pj_size_t pkt_len,
                      const pj_sockaddr_t* src_addr,
                      unsigned addr_len) {
    Peer* self = static_cast<Peer*>(pj_ice_strans_get_user_data(ice));
    char src[64];
    pj_sockaddr_print(src_addr, src, sizeof(src), 1);
    std::cout << "[rx] from=" << src << " data=";
    std::cout.write(static_cast<const char*>(pkt), pkt_len);
    std::cout << std::endl;
    if (self->has_peer && pj_sockaddr_cmp(src_addr, &self->peer_addr) == 0) {
      std::cout << "match=" << src << std::endl;
      char local_mapped[64];
      pj_sockaddr_print(&self->mapped_addr, local_mapped, sizeof(local_mapped),
                        1);
      std::cout << "connected local=" << local_mapped << " remote=" << src
                << std::endl;
    }
  }

  static void OnSentIce(pj_ice_strans* sock, pj_ssize_t sent) {
    std::cout << "sent=" << static_cast<long long>(sent) << std::endl;
  }

  static void OnNewCandidate(pj_ice_strans* ice_st,
                             const pj_ice_sess_cand* cand,
                             pj_bool_t end_of_cand) {
    if (cand) {
      char ip[64];
      pj_sockaddr_print(&cand->addr, ip, sizeof(ip), 1);
      const char* typ = "unknown";
      switch (cand->type) {
        case PJ_ICE_CAND_TYPE_HOST:
          typ = "host";
          break;
        case PJ_ICE_CAND_TYPE_SRFLX:
          typ = "srflx";
          break;
        case PJ_ICE_CAND_TYPE_RELAYED:
          typ = "relay";
          break;
        default:
          break;
      }
      std::string foundation;
      foundation.assign(cand->foundation.ptr, cand->foundation.slen);
      std::cout << "new-cand type=" << typ << " addr=" << ip
                << " comp=" << static_cast<int>(cand->comp_id)
                << " prio=" << cand->prio << " local_pref=" << cand->local_pref
                << " foundation=" << foundation
                << " end=" << (end_of_cand ? 1 : 0) << std::endl;

      Peer* self = static_cast<Peer*>(pj_ice_strans_get_user_data(ice_st));
      if (self && self->other && self->other->ice_) {
        pj_ice_sess_cand rc = *cand;
        pj_str_t rem_ufrag = pj_str(const_cast<char*>(self->ufrag_.c_str()));
        pj_str_t rem_pwd = pj_str(const_cast<char*>(self->pwd_.c_str()));
        pj_ice_strans_update_check_list(self->other->ice_, &rem_ufrag, &rem_pwd,
                                        1, &rc, end_of_cand);
      }
    } else {
      std::cout << "new-cand end=" << (end_of_cand ? 1 : 0) << std::endl;
      Peer* self = static_cast<Peer*>(pj_ice_strans_get_user_data(ice_st));
      if (self && self->other && self->other->ice_) {
        pj_str_t rem_ufrag = pj_str(const_cast<char*>(self->ufrag_.c_str()));
        pj_str_t rem_pwd = pj_str(const_cast<char*>(self->pwd_.c_str()));
        pj_ice_strans_update_check_list(self->other->ice_, &rem_ufrag, &rem_pwd,
                                        0, nullptr, PJ_TRUE);
      }
    }
  }

  static void OnIceComplete(pj_ice_strans* ice_st,
                            pj_ice_strans_op op,
                            pj_status_t status) {
    Peer* self = static_cast<Peer*>(pj_ice_strans_get_user_data(ice_st));
    if (op == PJ_ICE_STRANS_OP_INIT && status == PJ_SUCCESS) {
      pj_str_t ufrag = pj_str(const_cast<char*>(self->ufrag_.c_str()));
      pj_str_t pwd = pj_str(const_cast<char*>(self->pwd_.c_str()));
      pj_ice_strans_init_ice(ice_st,
                             self->controlling_ ? PJ_ICE_SESS_ROLE_CONTROLLING
                                                : PJ_ICE_SESS_ROLE_CONTROLLED,
                             &ufrag, &pwd);
      unsigned cnt = pj_ice_strans_get_cands_count(ice_st, 1);
      std::vector<pj_ice_sess_cand> cands(cnt);
      pj_ice_strans_enum_cands(ice_st, 1, &cnt, cands.data());
      self->local_cands_.assign(cands.begin(), cands.begin() + cnt);
      std::cout << self->formatSdpIce(ice_st, self->local_cands_) << std::endl;
      for (const auto& cand : self->local_cands_) {
        char ip[64];
        pj_sockaddr_print(&cand.addr, ip, sizeof(ip), 1);
        const char* typ = "unknown";
        switch (cand.type) {
          case PJ_ICE_CAND_TYPE_HOST:
            typ = "host";
            break;
          case PJ_ICE_CAND_TYPE_SRFLX:
            typ = "srflx";
            break;
          case PJ_ICE_CAND_TYPE_RELAYED:
            typ = "relay";
            break;
          default:
            break;
        }
        std::cout << "local-cand type=" << typ << " addr=" << ip
                  << " comp=" << static_cast<int>(cand.comp_id)
                  << " prio=" << cand.prio << std::endl;
      }
      self->init_ready_ = true;
      if (self->other && self->other->init_ready_) {
        pj_str_t rem_ufrag =
            pj_str(const_cast<char*>(self->other->ufrag_.c_str()));
        pj_str_t rem_pwd = pj_str(const_cast<char*>(self->other->pwd_.c_str()));
        unsigned rcnt = (unsigned)self->other->local_cands_.size();
        if (!self->started_) {
          pj_ice_strans_start_ice(ice_st, &rem_ufrag, &rem_pwd, rcnt,
                                  self->other->local_cands_.data());
          self->started_ = true;
        }
        if (!self->other->started_) {
          pj_str_t loc_ufrag = pj_str(const_cast<char*>(self->ufrag_.c_str()));
          pj_str_t loc_pwd = pj_str(const_cast<char*>(self->pwd_.c_str()));
          unsigned lcnt = (unsigned)self->local_cands_.size();
          pj_ice_strans_start_ice(self->other->ice_, &loc_ufrag, &loc_pwd, lcnt,
                                  self->local_cands_.data());
          self->other->started_ = true;
        }
      }
    } else if (op == PJ_ICE_STRANS_OP_NEGOTIATION) {
      if (status == PJ_SUCCESS) {
        const pj_ice_sess_check* pair = pj_ice_strans_get_valid_pair(ice_st, 1);
        if (pair) {
          char la[64];
          char ra[64];
          pj_sockaddr_print(&pair->lcand->addr, la, sizeof(la), 1);
          pj_sockaddr_print(&pair->rcand->addr, ra, sizeof(ra), 1);
          std::uint64_t pair_prio =
              (static_cast<std::uint64_t>(pair->prio.u32.hi) << 32) |
              static_cast<std::uint64_t>(pair->prio.u32.lo);
          std::cout << "nominated local=" << la << " remote=" << ra
                    << " pair-prio=" << pair_prio
                    << " local-prio=" << pair->lcand->prio
                    << " remote-prio=" << pair->rcand->prio << std::endl;
          self->mapped_addr = pair->lcand->addr;
          self->peer_addr = pair->rcand->addr;
          self->has_peer = PJ_TRUE;
          const char* msg = "ping";
          pj_ice_strans_sendto2(ice_st, 1, msg, std::strlen(msg),
                                &pair->rcand->addr,
                                pj_sockaddr_get_len(&pair->rcand->addr));
        }
      }
      self->finished = true;
    }
  }

 private:
  PjRuntime& rt;
  pj_ice_strans* ice_{nullptr};
  pj_ioqueue_op_key_t send_key{};
  pj_sockaddr mapped_addr{};
  pj_sockaddr peer_addr{};
  pj_sockaddr bound_addr{};
  pj_bool_t has_mapped{PJ_FALSE};
  pj_bool_t has_peer{PJ_FALSE};
  bool finished{false};
  Peer* other{nullptr};
  std::string name_;
  std::string ufrag_;
  std::string pwd_;
  bool init_ready_{false};
  std::vector<pj_ice_sess_cand> local_cands_;
  bool controlling_{true};
  bool started_{false};
};

int main() {
  PjRuntime rt;
  Peer a(rt, 50000, "pjnath-a", true);
  Peer b(rt, 50001, "pjnath-b", false);
  a.setOther(&b);
  b.setOther(&a);
  a.start();
  b.start();
  auto end = std::chrono::steady_clock::now() + std::chrono::seconds(30);
  while (!a.done() && !b.done() && std::chrono::steady_clock::now() < end) {
    pj_time_val delay;
    pj_timer_heap_poll(rt.getTimerHeap(), &delay);
    pj_ioqueue_poll(rt.getIoqueue(), &delay);
  }
  return 0;
}
