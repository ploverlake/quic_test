#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>
#include "cxxopts.hpp"
#include "juice/juice.h"
#include "lsquic.h"
#include "openssl/evp.h"
#include "openssl/rsa.h"
#include "openssl/ssl.h"
#include "openssl/x509.h"
#include "ryml.hpp"
#include "ryml_std.hpp"
#include "uv.h"

#define USE_EARLIEST_ADV_TICK 0

static void ts_print(const char* fmt, ...) {
  char msg[1024];
  va_list args;
  va_start(args, fmt);
  vsnprintf(msg, sizeof(msg), fmt, args);
  va_end(args);
  using namespace std::chrono;
  auto now = system_clock::now();
  auto tt = system_clock::to_time_t(now);
  auto ms_since_epoch =
      duration_cast<milliseconds>(now.time_since_epoch()).count();
  int ms = (int)(ms_since_epoch % 1000);
  std::tm tm;
  localtime_r(&tt, &tm);
  char timebuf[32];
  strftime(timebuf, sizeof(timebuf), "%Y-%m-%d %H:%M:%S", &tm);
  fprintf(stdout, "[%s.%03d] %s", timebuf, ms, msg);
  fflush(stdout);
}

static void jlog_cb(juice_log_level_t level, const char* message) {
  static const char* log_level_names[] = {"VERBOSE", "DEBUG", "INFO",
                                          "WARN",    "ERROR", "FATAL"};
  ts_print("[libjuice] [%s] %s\n", log_level_names[level], message);
}

static int lsq_log_buf(void* logger_ctx, const char* buf, size_t len) {
  ts_print("[lsquic] %.*s\n", (int)len, buf);
  return 0;
}

static bool parse_addr(const char* s, struct sockaddr_in* out) {
  std::string tmp = s ? s : "";
  auto pos = tmp.rfind(':');
  if (pos == std::string::npos) {
    return false;
  }

  const std::string host = tmp.substr(0, pos);
  const int port = std::atoi(tmp.c_str() + pos + 1);

  struct sockaddr_in sa = {};
  sa.sin_family = AF_INET;
  sa.sin_port = htons((uint16_t)port);
  inet_pton(AF_INET, host.c_str(), &sa.sin_addr);
  *out = sa;
  return true;
}

struct msg_queue {
  std::mutex m;
  std::condition_variable cv;
  std::deque<std::string> cands;
  bool remote_gathering_done = false;
  bool has_remote_sdp = false;
  std::array<char, JUICE_MAX_SDP_STRING_LEN> remote_sdp = {};
  bool server_ready = false;
};

struct peer_ctx {
  juice_agent_t* agent;
};

struct endpoint_ctx {
  endpoint_ctx(char name_,
               int port_,
               msg_queue* inbox_,
               msg_queue* outbox_,
               int is_client_,
               std::string stun_host_,
               uint16_t stun_port_)
      : name(name_),
        port(port_),
        stun_host(std::move(stun_host_)),
        stun_port(stun_port_),
        completed(false),
        agent(nullptr),
        inbox(inbox_),
        outbox(outbox_),
        local_addr{},
        remote_addr{},
        local_sa{},
        remote_sa{},
        engine(nullptr),
        is_client(is_client_),
        loop(nullptr),
        engine_timer{},
        hello_timer{},
        async_packet{},
        stream(nullptr),
        should_send(false),
        conn(nullptr) {}

  char name;
  int port;
  std::string stun_host;
  uint16_t stun_port;
  std::atomic<bool> completed;
  juice_agent_t* agent;
  msg_queue* inbox;
  msg_queue* outbox;
  std::array<char, JUICE_MAX_ADDRESS_STRING_LEN> local_addr;
  std::array<char, JUICE_MAX_ADDRESS_STRING_LEN> remote_addr;
  struct sockaddr_in local_sa;
  struct sockaddr_in remote_sa;
  lsquic_engine_t* engine;
  int is_client;
  uv_loop_t* loop;
  uv_timer_t engine_timer;
  uv_timer_t hello_timer;
  uv_async_t async_packet;
  std::mutex pkt_m;
  std::deque<std::vector<unsigned char>> pkt_q;
  lsquic_stream_t* stream;
  std::atomic<bool> should_send;
  lsquic_conn_t* conn;
};

struct stream_ctx {
  endpoint_ctx* ep;
};

struct conn_ctx {
  endpoint_ctx* ep;
};

static void on_state_changed(juice_agent_t* agent,
                             juice_state_t state,
                             void* user_ptr) {
  endpoint_ctx* ctx = static_cast<endpoint_ctx*>(user_ptr);
  ts_print("[JUICE %c] state=%s\n", ctx->name, juice_state_to_string(state));
  if (state == JUICE_STATE_COMPLETED) {
    ctx->completed = true;
    ctx->inbox->cv.notify_all();
    ctx->outbox->cv.notify_all();
  }
}

static void on_candidate(juice_agent_t* agent,
                         const char* sdp,
                         void* user_ptr) {
  endpoint_ctx* ctx = static_cast<endpoint_ctx*>(user_ptr);
  ts_print("[JUICE %c] got local candidate %s\n", ctx->name, sdp);

  // char full[JUICE_MAX_SDP_STRING_LEN];
  // juice_get_local_description(agent, full, sizeof(full));
  // printf("[JUICE %c] local sdp:\n%s\n", ctx->name, full);

  {
    std::lock_guard<std::mutex> lk(ctx->outbox->m);
    ctx->outbox->cands.emplace_back(sdp);
  }
  ctx->outbox->cv.notify_one();
}

static void on_gathering_done(juice_agent_t* agent, void* user_ptr) {
  endpoint_ctx* ctx = static_cast<endpoint_ctx*>(user_ptr);
  ts_print("[JUICE %c] local gathering done\n", ctx->name);

  // char full[JUICE_MAX_SDP_STRING_LEN];
  // juice_get_local_description(agent, full, sizeof(full));
  // printf("[JUICE %c] local sdp (done):\n%s\n", ctx->name, full);

  {
    std::lock_guard<std::mutex> lk(ctx->outbox->m);
    ctx->outbox->remote_gathering_done = true;
  }
  ctx->outbox->cv.notify_all();
}

static void on_recv(juice_agent_t* agent,
                    const char* data,
                    size_t size,
                    void* user_ptr) {
  endpoint_ctx* ctx = static_cast<endpoint_ctx*>(user_ptr);
  std::vector<unsigned char> pkt(size);
  memcpy(pkt.data(), data, size);
  {
    std::lock_guard<std::mutex> lk(ctx->pkt_m);
    ctx->pkt_q.emplace_back(std::move(pkt));
  }
  uv_async_send(&ctx->async_packet);
}

static int alpn_select_cb(SSL* ssl,
                          const unsigned char** out,
                          unsigned char* outlen,
                          const unsigned char* in,
                          unsigned int inlen,
                          void* arg) {
  const unsigned char* p = in;
  while (inlen > 0) {
    unsigned l = p[0];
    if (l + 1 > inlen)
      break;
    if (l == 8 && memcmp(p + 1, "quic-raw", 8) == 0) {
      *out = p + 1;
      *outlen = l;
      return SSL_TLSEXT_ERR_OK;
    }
    p += l + 1;
    inlen -= l + 1;
  }
  return SSL_TLSEXT_ERR_NOACK;
}

static struct ssl_ctx_st* get_ssl_ctx(void* peer_ctx0,
                                      const struct sockaddr* local) {
  static SSL_CTX* server_ctx = nullptr;

  if (server_ctx == nullptr) {
    server_ctx = SSL_CTX_new(TLS_method());
    if (!server_ctx) {
      return nullptr;
    }

    // Set the minimum and maximum protocol versions to TLS 1.3
    SSL_CTX_set_min_proto_version(server_ctx, TLS1_3_VERSION);
    SSL_CTX_set_max_proto_version(server_ctx, TLS1_3_VERSION);
    SSL_CTX_set_default_verify_paths(server_ctx);

    // Generate a self-signed certificate
    auto cert =
        std::unique_ptr<X509, decltype(&X509_free)>(X509_new(), X509_free);
    if (!cert) {
      return nullptr;
    }
    ASN1_INTEGER_set(X509_get_serialNumber(cert.get()), 1);
    X509_gmtime_adj(X509_getm_notBefore(cert.get()), 0);
    X509_gmtime_adj(X509_getm_notAfter(cert.get()), 31536000L);

    // Set the subject name in the certificate
    auto name = std::unique_ptr<X509_NAME, decltype(&X509_NAME_free)>(
        X509_NAME_new(), X509_NAME_free);
    if (!name) {
      return nullptr;
    }
    X509_NAME_add_entry_by_txt(
        name.get(), "CN", MBSTRING_ASC,
        reinterpret_cast<const unsigned char*>("juice_lsquic_test"), -1, -1, 0);
    X509_set_subject_name(cert.get(), name.get());
    X509_set_issuer_name(cert.get(), name.get());

    // Generate a RSA key pair
    auto pkey = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>(
        EVP_PKEY_new(), EVP_PKEY_free);
    auto rsa = std::unique_ptr<RSA, decltype(&RSA_free)>(RSA_new(), RSA_free);
    auto e = std::unique_ptr<BIGNUM, decltype(&BN_free)>(BN_new(), BN_free);
    if (!pkey || !rsa || !e) {
      return nullptr;
    }
    BN_set_word(e.get(), RSA_F4);
    RSA_generate_key_ex(rsa.get(), 2048, e.get(), nullptr);
    EVP_PKEY_assign_RSA(pkey.get(), rsa.release());

    // Set the public key in the certificate
    X509_set_pubkey(cert.get(), pkey.get());
    X509_sign(cert.get(), pkey.get(), EVP_sha256());

    // Set the certificate in the SSL context
    SSL_CTX_use_certificate(server_ctx, cert.get());
    SSL_CTX_use_PrivateKey(server_ctx, pkey.get());
    SSL_CTX_check_private_key(server_ctx);

    // Set the verify mode in the SSL context
    SSL_CTX_set_verify(server_ctx, SSL_VERIFY_NONE, nullptr);
    SSL_CTX_set_alpn_select_cb(server_ctx, alpn_select_cb, nullptr);
  }

  return server_ctx;
}

static void on_hsk_done(lsquic_conn_t* c, enum lsquic_hsk_status s) {
  conn_ctx* cc = reinterpret_cast<conn_ctx*>(lsquic_conn_get_ctx(c));
  char who = cc && cc->ep ? cc->ep->name : '?';
  if (s == LSQ_HSK_OK) {
    ts_print("[LSQUIC %c] Handshake done!\n", who);
    lsquic_conn_make_stream(c);
  } else {
    ts_print("[LSQUIC %c] Handshake failed!\n", who);
  }
}

static lsquic_conn_ctx_t* on_new_conn(void* stream_if_ctx, lsquic_conn_t* c) {
  endpoint_ctx* ep = static_cast<endpoint_ctx*>(stream_if_ctx);
  const struct sockaddr* local;
  const struct sockaddr* peer;
  if (lsquic_conn_get_sockaddr(c, &local, &peer) == 0) {
    char lbuf[128], pbuf[128];
    if (local->sa_family == AF_INET) {
      const struct sockaddr_in* sa4 =
          reinterpret_cast<const struct sockaddr_in*>(local);
      inet_ntop(AF_INET, &sa4->sin_addr, lbuf, sizeof(lbuf));
      size_t len = strlen(lbuf);
      snprintf(lbuf + len, sizeof(lbuf) - len, ":%hu", ntohs(sa4->sin_port));
    }
    if (peer->sa_family == AF_INET) {
      const struct sockaddr_in* sa4 =
          reinterpret_cast<const struct sockaddr_in*>(peer);
      inet_ntop(AF_INET, &sa4->sin_addr, pbuf, sizeof(pbuf));
      size_t len = strlen(pbuf);
      snprintf(pbuf + len, sizeof(pbuf) - len, ":%hu", ntohs(sa4->sin_port));
    }
    ts_print("[LSQUIC %c] New connection! local=%s peer=%s\n", ep->name, lbuf,
             pbuf);
  }
  return reinterpret_cast<lsquic_conn_ctx_t*>(new conn_ctx{ep});
}

static lsquic_stream_ctx_t* on_new_stream(void* stream_if_ctx,
                                          lsquic_stream_t* s) {
  endpoint_ctx* ep = static_cast<endpoint_ctx*>(stream_if_ctx);
  stream_ctx* c = new stream_ctx{ep};
  ep->stream = s;
  if (ep->is_client)
    lsquic_stream_wantwrite(s, 1);
  lsquic_stream_wantread(s, 1);
  ts_print("[LSQUIC %c] new stream=%p\n", ep->name, static_cast<void*>(s));
  return reinterpret_cast<lsquic_stream_ctx_t*>(c);
}

static void on_read(lsquic_stream_t* s, lsquic_stream_ctx_t* h) {
  char buf[4096];
  ssize_t n = lsquic_stream_read(s, buf, sizeof(buf));
  if (n > 0) {
    stream_ctx* c = reinterpret_cast<stream_ctx*>(h);
    ts_print("[LSQUIC %c] received: %.*s\n", c->ep->name, (int)n, buf);
    if (!c->ep->is_client) {
      const char* reply = "Received Hello World";
      lsquic_stream_write(s, reply, strlen(reply));
      lsquic_stream_flush(s);
      lsquic_stream_wantwrite(s, 0);
    }
  }
}
static void on_write(lsquic_stream_t* s, lsquic_stream_ctx_t* h) {
  stream_ctx* c = reinterpret_cast<stream_ctx*>(h);
  if (!c->ep->is_client) {
    lsquic_stream_wantwrite(s, 0);
    return;
  }
  if (c->ep->stream != s) {
    lsquic_stream_wantwrite(s, 0);
    return;
  }
  if (!c->ep->should_send.load()) {
    lsquic_stream_wantwrite(s, 0);
    return;
  }
  const char* msg = "Hello World";
  ssize_t n = lsquic_stream_write(s, msg, strlen(msg));
  if (n > 0) {
    lsquic_stream_flush(s);
    c->ep->should_send = false;
    lsquic_stream_wantwrite(s, 0);
  } else if (n == 0) {
    lsquic_stream_wantwrite(s, 1);
    ts_print("[LSQUIC %c] write would block\n", c->ep->name);
  }
}

static void on_close(lsquic_stream_t* s, lsquic_stream_ctx_t* h) {
  delete reinterpret_cast<stream_ctx*>(h);
}

static void on_conn_closed(lsquic_conn_t* c) {
  conn_ctx* cc = reinterpret_cast<conn_ctx*>(lsquic_conn_get_ctx(c));
  if (cc) {
    if (cc->ep)
      ts_print("[LSQUIC %c] conn closed\n", cc->ep->name);
    delete cc;
  }
}

static int packets_out(void* ctx0,
                       const struct lsquic_out_spec* spec,
                       unsigned n) {
  peer_ctx* p = static_cast<peer_ctx*>(ctx0);
  unsigned sent = 0;
  for (unsigned i = 0; i < n; ++i) {
    size_t total = 0;
    for (size_t j = 0; j < spec[i].iovlen; ++j)
      total += spec[i].iov[j].iov_len;
    std::vector<unsigned char> buf(total);
    size_t off = 0;
    for (size_t j = 0; j < spec[i].iovlen; ++j) {
      memcpy(buf.data() + off, spec[i].iov[j].iov_base, spec[i].iov[j].iov_len);
      off += spec[i].iov[j].iov_len;
    }
    juice_agent_t* agent = static_cast<juice_agent_t*>(
        spec[i].peer_ctx ? spec[i].peer_ctx : p->agent);
    int r = juice_send(agent, reinterpret_cast<const char*>(buf.data()), total);
    if (r == 0)
      sent++;
    else
      break;
  }
  return sent == 0 ? -1 : (int)sent;
}

static void async_pkt_cb(uv_async_t* handle) {
  endpoint_ctx* ctx = static_cast<endpoint_ctx*>(handle->data);
  if (!ctx->engine)
    return;
  for (;;) {
    std::vector<unsigned char> pkt;
    {
      std::unique_lock<std::mutex> lock(ctx->pkt_m);
      if (ctx->pkt_q.empty()) {
        break;
      }
      pkt = std::move(ctx->pkt_q.front());
      ctx->pkt_q.pop_front();
    }
    int rc = lsquic_engine_packet_in(
        ctx->engine, pkt.data(), pkt.size(),
        reinterpret_cast<const struct sockaddr*>(&ctx->local_sa),
        reinterpret_cast<const struct sockaddr*>(&ctx->remote_sa), ctx->agent,
        0);
  }
  lsquic_engine_process_conns(ctx->engine);
  if (lsquic_engine_has_unsent_packets(ctx->engine))
    lsquic_engine_send_unsent_packets(ctx->engine);
}

static void engine_timer_cb(uv_timer_t* handle) {
  endpoint_ctx* ctx = static_cast<endpoint_ctx*>(handle->data);
  if (!ctx->engine)
    return;
  lsquic_engine_process_conns(ctx->engine);
  if (lsquic_engine_has_unsent_packets(ctx->engine))
    lsquic_engine_send_unsent_packets(ctx->engine);

#if USE_EARLIEST_ADV_TICK
  int diff_us;
  unsigned long next_ms = 10;
  if (lsquic_engine_earliest_adv_tick(ctx->engine, &diff_us)) {
    if (diff_us <= 0)
      next_ms = 0;
    else
      next_ms = (unsigned long)((diff_us + 999) / 1000);
  }
  uv_timer_start(&ctx->engine_timer, engine_timer_cb, next_ms, 0);
#endif
}

static void hello_timer_cb(uv_timer_t* handle) {
  endpoint_ctx* ctx = static_cast<endpoint_ctx*>(handle->data);
  if (ctx->is_client && ctx->stream) {
    ctx->should_send = true;
    lsquic_stream_wantwrite(ctx->stream, 1);
    ts_print("[LSQUIC %c] schedule send Hello World\n", ctx->name);
  }
}

static const struct lsquic_stream_if sif = {
    .on_new_conn = on_new_conn,
    .on_conn_closed = on_conn_closed,
    .on_new_stream = on_new_stream,
    .on_read = on_read,
    .on_write = on_write,
    .on_close = on_close,
    .on_hsk_done = on_hsk_done,
};

static void endpoint_thread(endpoint_ctx* ctx) {
  ts_print("[JUICE %c] thread start port=%d client=%d\n", ctx->name, ctx->port,
           ctx->is_client);
  ctx->loop = uv_loop_new();
  ctx->should_send = false;
  ctx->stream = nullptr;
  ctx->conn = nullptr;
  uv_async_init(ctx->loop, &ctx->async_packet, async_pkt_cb);
  ctx->async_packet.data = ctx;

  juice_config_t cfg;
  memset(&cfg, 0, sizeof(cfg));
  cfg.stun_server_host = ctx->stun_host.c_str();
  cfg.stun_server_port = ctx->stun_port;
  cfg.concurrency_mode = JUICE_CONCURRENCY_MODE_THREAD;
  cfg.local_port_range_begin = (uint16_t)ctx->port;
  cfg.local_port_range_end = (uint16_t)ctx->port;
  cfg.cb_state_changed = on_state_changed;
  cfg.cb_candidate = on_candidate;
  cfg.cb_gathering_done = on_gathering_done;
  cfg.cb_recv = on_recv;
  cfg.user_ptr = ctx;
  ctx->agent = juice_create(&cfg);

  char sdp_local[JUICE_MAX_SDP_STRING_LEN];
  juice_get_local_description(ctx->agent, sdp_local, sizeof(sdp_local));
  {
    std::lock_guard<std::mutex> lk(ctx->outbox->m);
    strncpy(ctx->outbox->remote_sdp.data(), sdp_local,
            ctx->outbox->remote_sdp.size());
    ctx->outbox->remote_sdp[ctx->outbox->remote_sdp.size() - 1] = '\0';
    ctx->outbox->has_remote_sdp = true;
  }
  ctx->outbox->cv.notify_all();

  {
    std::unique_lock<std::mutex> lock(ctx->inbox->m);
    ctx->inbox->cv.wait(lock, [&] { return ctx->inbox->has_remote_sdp; });
  }

  {
    std::unique_lock<std::mutex> lock(ctx->inbox->m);
    juice_set_remote_description(ctx->agent, ctx->inbox->remote_sdp.data());
  }

  juice_gather_candidates(ctx->agent);
  ts_print("[JUICE %c] start gatherring\n", ctx->name);

  int remote_gathering_set = 0;
  while (!ctx->completed.load()) {
    bool performed = false;

    for (;;) {
      std::string cand;
      {
        std::unique_lock<std::mutex> lock(ctx->inbox->m);
        if (ctx->inbox->cands.empty()) {
          break;
        }
        cand = std::move(ctx->inbox->cands.front());
        ctx->inbox->cands.pop_front();
      }
      ts_print("[JUICE %c] add remote %s\n", ctx->name, cand.c_str());
      juice_add_remote_candidate(ctx->agent, cand.c_str());
      performed = true;
    }

    bool should_set_remote_done = false;
    {
      std::unique_lock<std::mutex> lock(ctx->inbox->m);
      if (ctx->inbox->remote_gathering_done && ctx->inbox->cands.empty() &&
          !remote_gathering_set) {
        should_set_remote_done = true;
      }
    }
    if (should_set_remote_done) {
      ts_print("[JUICE %c] set remote gathering done\n", ctx->name);
      juice_set_remote_gathering_done(ctx->agent);
      remote_gathering_set = 1;
      performed = true;
    }

    if (!performed) {
      std::unique_lock<std::mutex> lock(ctx->inbox->m);
      ctx->inbox->cv.wait(lock, [&] {
        return ctx->completed.load() || !ctx->inbox->cands.empty() ||
               (ctx->inbox->remote_gathering_done &&
                ctx->inbox->cands.empty() && !remote_gathering_set);
      });
    }
  }

  char local[JUICE_MAX_ADDRESS_STRING_LEN];
  char remote[JUICE_MAX_ADDRESS_STRING_LEN];
  if (juice_get_selected_addresses(ctx->agent, local, sizeof(local), remote,
                                   sizeof(remote)) == 0) {
    strncpy(ctx->local_addr.data(), local, ctx->local_addr.size());
    ctx->local_addr[ctx->local_addr.size() - 1] = '\0';
    strncpy(ctx->remote_addr.data(), remote, ctx->remote_addr.size());
    ctx->remote_addr[ctx->remote_addr.size() - 1] = '\0';
    parse_addr(local, &ctx->local_sa);
    parse_addr(remote, &ctx->remote_sa);
    ts_print("[JUICE %c] selected local=%s remote=%s\n", ctx->name, local,
             remote);
  }

  peer_ctx pctx = {.agent = ctx->agent};
  struct lsquic_engine_settings se;
  lsquic_engine_init_settings(&se, ctx->is_client ? 0 : LSENG_SERVER);
  se.es_versions = LSQUIC_IETF_VERSIONS;
  se.es_rw_once = 1;
  struct lsquic_engine_api api = {0};
  api.ea_settings = &se;
  api.ea_stream_if = &sif;
  api.ea_packets_out = packets_out;
  api.ea_packets_out_ctx = &pctx;
  if (!ctx->is_client)
    api.ea_get_ssl_ctx = get_ssl_ctx;
  api.ea_alpn = "quic-raw";
  api.ea_stream_if_ctx = ctx;
  ctx->engine = lsquic_engine_new(ctx->is_client ? 0 : LSENG_SERVER, &api);
  ts_print("[LSQUIC %c] new engine=%p\n", ctx->name,
           static_cast<void*>(ctx->engine));
  if (!ctx->engine) {
    ts_print("[LSQUIC %c] failed to create engine\n", ctx->name);
    return;
  }

  uv_timer_init(ctx->loop, &ctx->engine_timer);
  ctx->engine_timer.data = ctx;
#if USE_EARLIEST_ADV_TICK
  uv_timer_start(&ctx->engine_timer, engine_timer_cb, 1, 0);
#else
  uv_timer_start(&ctx->engine_timer, engine_timer_cb, 10, 10);
#endif

  if (!ctx->is_client) {
    bool changed = false;
    {
      std::lock_guard<std::mutex> lock(ctx->outbox->m);
      if (!ctx->outbox->server_ready) {
        ts_print("[LSQUIC %c] server_ready set\n", ctx->name);
        ctx->outbox->server_ready = true;
        changed = true;
      }
    }
    if (changed) {
      ctx->outbox->cv.notify_all();
    }
  } else {
    {
      std::unique_lock<std::mutex> lock(ctx->inbox->m);
      ctx->inbox->cv.wait(lock, [&] { return ctx->inbox->server_ready; });
    }
    lsquic_conn_t* conn = lsquic_engine_connect(
        ctx->engine, N_LSQVER,
        reinterpret_cast<const struct sockaddr*>(&ctx->local_sa),
        reinterpret_cast<const struct sockaddr*>(&ctx->remote_sa), ctx->agent,
        nullptr, nullptr, 0, nullptr, 0, nullptr, 0);
    ts_print("[LSQUIC %c] connect conn=%p local=%s remote=%s\n", ctx->name,
             static_cast<void*>(conn), ctx->local_addr.data(),
             ctx->remote_addr.data());
    ctx->conn = conn;

    uv_timer_init(ctx->loop, &ctx->hello_timer);
    ctx->hello_timer.data = ctx;
    uv_timer_start(&ctx->hello_timer, hello_timer_cb, 1000, 3000);
  }
  uv_run(ctx->loop, UV_RUN_DEFAULT);
}

static std::optional<std::pair<std::string, uint16_t>> get_stun_server() {
#ifndef CONFIG_ROOT
  std::string config_file = "";
#else
  std::string config_file = std::string(CONFIG_ROOT) + "/config.yaml";
#endif

  if (!std::filesystem::exists(config_file)) {
    ts_print("[ERROR] Config file '%s' does not exist\n", config_file.c_str());
    return std::nullopt;
  }

  std::ifstream ifs(config_file);
  if (!ifs.is_open()) {
    ts_print("[ERROR] Failed to open config file '%s'\n", config_file.c_str());
    return std::nullopt;
  }

  std::string stun_host;
  uint16_t stun_port = 0;

  std::string content((std::istreambuf_iterator<char>(ifs)),
                      std::istreambuf_iterator<char>());
  ryml::Tree tree = ryml::parse_in_arena(ryml::to_csubstr(content));
  if (tree.rootref().has_child("stun_server")) {
    auto stun = tree["stun_server"];
    if (stun.has_child("host")) {
      stun["host"] >> stun_host;
    }
    if (stun.has_child("port")) {
      stun["port"] >> stun_port;
    }
  }

  if (stun_host.empty()) {
    ts_print("[ERROR] stun host is empty\n");
    return std::nullopt;
  }
  if (stun_port == 0) {
    ts_print("[ERROR] stun port is 0\n");
    return std::nullopt;
  }

  return std::make_pair(stun_host, stun_port);
}

int main(int argc, char** argv) {
  cxxopts::Options options("juice_lsquic_test", "lsquic + libjuice test");
  options.add_options()("v,verbose", "Enable verbose logs",
                        cxxopts::value<bool>()->default_value("false"))(
      "h,help", "Show help");
  auto result = options.parse(argc, argv);
  if (result.count("help")) {
    std::cout << options.help() << std::endl;
    return 0;
  }

  bool verbose = result["verbose"].as<bool>();

  auto stun_opt = get_stun_server();
  if (!stun_opt) {
    ts_print("[ERROR] Failed to get stun server\n");
    return -1;
  }
  auto [stun_host, stun_port] = *stun_opt;

  ts_print("[INFO] stun_host=%s, stun_port=%d\n", stun_host.c_str(), stun_port);

  juice_set_log_level(verbose ? JUICE_LOG_LEVEL_DEBUG : JUICE_LOG_LEVEL_NONE);
  juice_set_log_handler(jlog_cb);

  lsquic_set_log_level("debug");
  struct lsquic_logger_if lif = {.log_buf = lsq_log_buf};
  if (verbose) {
    lsquic_logger_init(&lif, nullptr, LLTS_NONE);
  }

  lsquic_global_init(LSQUIC_GLOBAL_CLIENT | LSQUIC_GLOBAL_SERVER);

  msg_queue a_to_b, b_to_a;
  endpoint_ctx a('A', 50001, &a_to_b, &b_to_a, 1, stun_host, stun_port);
  endpoint_ctx b('B', 60001, &b_to_a, &a_to_b, 0, stun_host, stun_port);

  std::thread ta(endpoint_thread, &a);
  std::thread tb(endpoint_thread, &b);

  ta.join();
  tb.join();

  lsquic_global_cleanup();
  return 0;
}
