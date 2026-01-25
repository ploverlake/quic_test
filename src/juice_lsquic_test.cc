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
#include <string_view>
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

static const char* get_ver_str(enum lsquic_version ver) {
  switch (ver) {
    case LSQVER_043:
      return "Q043";
    case LSQVER_046:
      return "Q046";
    case LSQVER_050:
      return "Q050";
    case LSQVER_ID27:
      return "IETF-Draft-27";
    case LSQVER_ID29:
      return "IETF-Draft-29";
    case LSQVER_I001:
      return "IETF-v1";
    case LSQVER_I002:
      return "IETF-v2";
    case LSQVER_RESVED:
      return "Reserved";
    default:
      return "Unknown";
  }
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

struct msg_queue {
  std::mutex m;
  std::condition_variable cv;
  std::deque<std::string> cands;
  bool remote_gathering_done = false;
  bool has_remote_sdp = false;
  std::array<char, JUICE_MAX_SDP_STRING_LEN> remote_sdp = {};
  bool server_ready = false;
};

template <typename T>
struct lsquic_ctx {
  T* ep;
};

class Endpoint;
using stream_ctx = lsquic_ctx<Endpoint>;
using conn_ctx = lsquic_ctx<Endpoint>;

class Endpoint {
 public:
  Endpoint(char name,
           int port,
           msg_queue* inbox,
           msg_queue* outbox,
           int is_client,
           std::string stun_host,
           uint16_t stun_port)
      : name_(name),
        is_client_(is_client),
        port_(port),
        stun_host_(std::move(stun_host)),
        stun_port_(stun_port),
        completed_(false),
        should_send_(false),
        inbox_(inbox),
        outbox_(outbox),
        agent_(nullptr),
        local_addr_{},
        remote_addr_{},
        local_sa_{},
        remote_sa_{},
        loop_(nullptr),
        engine_timer_{},
        hello_timer_{},
        async_packet_{},
        engine_(nullptr),
        conn_(nullptr),
        stream_(nullptr) {}

  ~Endpoint() {
    // Cleanup handled in run loop or separate method if needed
  }

  void run() {
    ts_print("[JUICE %c] thread start port=%d client=%d\n", name_, port_,
             is_client_);
    loop_ = uv_loop_new();
    should_send_ = false;
    stream_ = nullptr;
    conn_ = nullptr;
    uv_async_init(loop_, &async_packet_, async_pkt_cb);
    async_packet_.data = this;

    juice_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.stun_server_host = stun_host_.c_str();
    cfg.stun_server_port = stun_port_;
    cfg.concurrency_mode = JUICE_CONCURRENCY_MODE_THREAD;
    cfg.local_port_range_begin = (uint16_t)port_;
    cfg.local_port_range_end = (uint16_t)port_;
    cfg.cb_state_changed = on_state_changed;
    cfg.cb_candidate = on_candidate;
    cfg.cb_gathering_done = on_gathering_done;
    cfg.cb_recv = on_recv;
    cfg.user_ptr = this;
    agent_ = juice_create(&cfg);

    char sdp_local[JUICE_MAX_SDP_STRING_LEN];
    juice_get_local_description(agent_, sdp_local, sizeof(sdp_local));
    {
      std::lock_guard<std::mutex> lk(outbox_->m);
      strncpy(outbox_->remote_sdp.data(), sdp_local,
              outbox_->remote_sdp.size());
      outbox_->remote_sdp[outbox_->remote_sdp.size() - 1] = '\0';
      outbox_->has_remote_sdp = true;
    }
    outbox_->cv.notify_all();

    {
      std::unique_lock<std::mutex> lock(inbox_->m);
      inbox_->cv.wait(lock, [&] { return inbox_->has_remote_sdp; });
    }

    {
      std::unique_lock<std::mutex> lock(inbox_->m);
      juice_set_remote_description(agent_, inbox_->remote_sdp.data());
    }

    juice_gather_candidates(agent_);
    ts_print("[JUICE %c] start gatherring\n", name_);

    int remote_gathering_set = 0;
    while (!completed_.load()) {
      bool performed = false;

      for (;;) {
        std::string cand;
        {
          std::unique_lock<std::mutex> lock(inbox_->m);
          if (inbox_->cands.empty()) {
            break;
          }
          cand = std::move(inbox_->cands.front());
          inbox_->cands.pop_front();
        }
        ts_print("[JUICE %c] add remote %s\n", name_, cand.c_str());
        juice_add_remote_candidate(agent_, cand.c_str());
        performed = true;
      }

      bool should_set_remote_done = false;
      {
        std::unique_lock<std::mutex> lock(inbox_->m);
        if (inbox_->remote_gathering_done && inbox_->cands.empty() &&
            !remote_gathering_set) {
          should_set_remote_done = true;
        }
      }
      if (should_set_remote_done) {
        ts_print("[JUICE %c] set remote gathering done\n", name_);
        juice_set_remote_gathering_done(agent_);
        remote_gathering_set = 1;
        performed = true;
      }

      if (!performed) {
        std::unique_lock<std::mutex> lock(inbox_->m);
        inbox_->cv.wait(lock, [&] {
          return completed_.load() || !inbox_->cands.empty() ||
                 (inbox_->remote_gathering_done && inbox_->cands.empty() &&
                  !remote_gathering_set);
        });
      }
    }

    char local[JUICE_MAX_ADDRESS_STRING_LEN];
    char remote[JUICE_MAX_ADDRESS_STRING_LEN];
    if (juice_get_selected_addresses(agent_, local, sizeof(local), remote,
                                     sizeof(remote)) == 0) {
      strncpy(local_addr_.data(), local, local_addr_.size());
      local_addr_[local_addr_.size() - 1] = '\0';
      strncpy(remote_addr_.data(), remote, remote_addr_.size());
      remote_addr_[remote_addr_.size() - 1] = '\0';
      parse_addr(local, &local_sa_);
      parse_addr(remote, &remote_sa_);
      ts_print("[JUICE %c] selected local=%s remote=%s\n", name_, local,
               remote);
    }

    struct lsquic_engine_settings se;
    lsquic_engine_init_settings(&se, is_client_ ? 0 : LSENG_SERVER);
    se.es_versions = LSQUIC_SUPPORTED_VERSIONS;
    se.es_rw_once = 1;
    struct lsquic_engine_api api = {0};
    api.ea_settings = &se;
    api.ea_stream_if = &stream_if;
    api.ea_packets_out = packets_out;
    api.ea_packets_out_ctx = this;
    api.ea_get_ssl_ctx = is_client_ ? get_client_ssl_ctx : get_server_ssl_ctx;
    api.ea_stream_if_ctx = this;
    engine_ = lsquic_engine_new(is_client_ ? 0 : LSENG_SERVER, &api);
    ts_print("[LSQUIC %c] new engine=%p\n", name_, static_cast<void*>(engine_));
    if (!engine_) {
      ts_print("[LSQUIC %c] failed to create engine\n", name_);
      return;
    }

    uv_timer_init(loop_, &engine_timer_);
    engine_timer_.data = this;

#if USE_EARLIEST_ADV_TICK
    uv_timer_start(&engine_timer_, engine_timer_cb, 1, 0);
#else
    uv_timer_start(&engine_timer_, engine_timer_cb, 10, 10);
#endif

    if (!is_client_) {
      bool changed = false;
      {
        std::lock_guard<std::mutex> lock(outbox_->m);
        if (!outbox_->server_ready) {
          ts_print("[LSQUIC %c] server_ready set\n", name_);
          outbox_->server_ready = true;
          changed = true;
        }
      }
      if (changed) {
        outbox_->cv.notify_all();
      }
    } else {
      {
        std::unique_lock<std::mutex> lock(inbox_->m);
        inbox_->cv.wait(lock, [&] { return inbox_->server_ready; });
      }
      lsquic_conn_t* conn = lsquic_engine_connect(
          engine_, N_LSQVER,
          reinterpret_cast<const struct sockaddr*>(&local_sa_),
          reinterpret_cast<const struct sockaddr*>(&remote_sa_), agent_,
          nullptr, nullptr, 0, nullptr, 0, nullptr, 0);
      ts_print("[LSQUIC %c] connect conn=%p local=%s remote=%s\n", name_,
               static_cast<void*>(conn), local_addr_.data(),
               remote_addr_.data());
      conn_ = conn;

      uv_timer_init(loop_, &hello_timer_);
      hello_timer_.data = this;
      uv_timer_start(&hello_timer_, hello_timer_cb, 1000, 3000);
    }
    uv_run(loop_, UV_RUN_DEFAULT);
  }

 private:
  // Juice callbacks
  static void on_state_changed(juice_agent_t* agent,
                               juice_state_t state,
                               void* user_ptr) {
    Endpoint* self = static_cast<Endpoint*>(user_ptr);
    ts_print("[JUICE %c] state=%s\n", self->name_,
             juice_state_to_string(state));
    if (state == JUICE_STATE_COMPLETED) {
      self->completed_ = true;
      self->inbox_->cv.notify_all();
      self->outbox_->cv.notify_all();
    }
  }

  static void on_candidate(juice_agent_t* agent,
                           const char* sdp,
                           void* user_ptr) {
    Endpoint* self = static_cast<Endpoint*>(user_ptr);
    ts_print("[JUICE %c] got local candidate %s\n", self->name_, sdp);

    // char full[JUICE_MAX_SDP_STRING_LEN];
    // juice_get_local_description(agent, full, sizeof(full));
    // printf("[JUICE %c] local sdp:\n%s\n", self->name_, full);

    {
      std::lock_guard<std::mutex> lk(self->outbox_->m);
      self->outbox_->cands.emplace_back(sdp);
    }
    self->outbox_->cv.notify_one();
  }

  static void on_gathering_done(juice_agent_t* agent, void* user_ptr) {
    Endpoint* self = static_cast<Endpoint*>(user_ptr);
    ts_print("[JUICE %c] local gathering done\n", self->name_);

    // char full[JUICE_MAX_SDP_STRING_LEN];
    // juice_get_local_description(agent, full, sizeof(full));
    // printf("[JUICE %c] local sdp (done):\n%s\n", self->name_, full);

    {
      std::lock_guard<std::mutex> lk(self->outbox_->m);
      self->outbox_->remote_gathering_done = true;
    }
    self->outbox_->cv.notify_all();
  }

  static void on_recv(juice_agent_t* agent,
                      const char* data,
                      size_t size,
                      void* user_ptr) {
    Endpoint* self = static_cast<Endpoint*>(user_ptr);
    std::vector<unsigned char> pkt(size);
    memcpy(pkt.data(), data, size);
    {
      std::lock_guard<std::mutex> lk(self->pkt_m_);
      self->pkt_q_.emplace_back(std::move(pkt));
    }
    uv_async_send(&self->async_packet_);
  }

  static struct ssl_ctx_st* get_server_ssl_ctx(void* peer_ctx,
                                               const struct sockaddr* local) {
    static SSL_CTX* server_ctx = nullptr;
    if (server_ctx != nullptr) {
      return server_ctx;
    }

    auto ctx = std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)>(
        SSL_CTX_new(TLS_method()), SSL_CTX_free);
    if (!ctx) {
      return nullptr;
    }

    // Set the minimum and maximum protocol versions to TLS 1.3
    SSL_CTX_set_min_proto_version(ctx.get(), TLS1_3_VERSION);
    SSL_CTX_set_max_proto_version(ctx.get(), TLS1_3_VERSION);
    SSL_CTX_set_default_verify_paths(ctx.get());

    // Generate a self-signed certificate
    auto cert =
        std::unique_ptr<X509, decltype(&X509_free)>(X509_new(), X509_free);
    if (!cert) {
      return nullptr;
    }
    if (X509_set_version(cert.get(), 2) != 1) {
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
        reinterpret_cast<const unsigned char*>(kCertCN.data()),
        static_cast<int>(kCertCN.size()), -1, 0);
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

    auto sans = std::unique_ptr<GENERAL_NAMES, decltype(&GENERAL_NAMES_free)>(
        GENERAL_NAMES_new(), GENERAL_NAMES_free);
    if (!sans) {
      return nullptr;
    }

    auto dns_san = std::unique_ptr<GENERAL_NAME, decltype(&GENERAL_NAME_free)>(
        GENERAL_NAME_new(), GENERAL_NAME_free);
    if (!dns_san) {
      return nullptr;
    }
    auto dns_name =
        std::unique_ptr<ASN1_IA5STRING, decltype(&ASN1_IA5STRING_free)>(
            ASN1_IA5STRING_new(), ASN1_IA5STRING_free);
    if (!dns_name) {
      return nullptr;
    }
    if (ASN1_STRING_set(dns_name.get(), kCertHost.data(),
                        static_cast<int>(kCertHost.size())) != 1) {
      return nullptr;
    }
    GENERAL_NAME_set0_value(dns_san.get(), GEN_DNS, dns_name.release());
    if (sk_GENERAL_NAME_push(sans.get(), dns_san.get()) != 1) {
      return nullptr;
    }
    dns_san.release();

    const int ext_ret =
        X509_add1_ext_i2d(cert.get(), NID_subject_alt_name, sans.get(), 0, 0);
    if (ext_ret <= 0) {
      return nullptr;
    }

    X509_sign(cert.get(), pkey.get(), EVP_sha256());

    // Set the certificate in the SSL context
    if (SSL_CTX_use_certificate(ctx.get(), cert.get()) != 1) {
      return nullptr;
    }
    if (SSL_CTX_use_PrivateKey(ctx.get(), pkey.get()) != 1) {
      return nullptr;
    }
    if (SSL_CTX_check_private_key(ctx.get()) != 1) {
      return nullptr;
    }

    // Do not verify the client certificate
    SSL_CTX_set_verify(ctx.get(), SSL_VERIFY_NONE, nullptr);
    SSL_CTX_set_alpn_select_cb(ctx.get(), alpn_select_cb, nullptr);

    server_ctx = ctx.release();
    return server_ctx;
  }

  static struct ssl_ctx_st* get_client_ssl_ctx(void* peer_ctx,
                                               const struct sockaddr* local) {
    static SSL_CTX* client_ctx = nullptr;
    if (client_ctx != nullptr) {
      return client_ctx;
    }

    auto ctx = std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)>(
        SSL_CTX_new(TLS_method()), SSL_CTX_free);
    if (!ctx) {
      return nullptr;
    }

    // Set the minimum and maximum protocol versions to TLS 1.3
    SSL_CTX_set_min_proto_version(ctx.get(), TLS1_3_VERSION);
    SSL_CTX_set_max_proto_version(ctx.get(), TLS1_3_VERSION);
    SSL_CTX_set_default_verify_paths(ctx.get());

    X509_VERIFY_PARAM* param = SSL_CTX_get0_param(ctx.get());
    if (!param) {
      return nullptr;
    }

    X509_VERIFY_PARAM_set_hostflags(param, X509_CHECK_FLAG_NEVER_CHECK_SUBJECT);
    int ret =
        X509_VERIFY_PARAM_set1_host(param, kCertHost.data(), kCertHost.size());
    if (ret != 1) {
      return nullptr;
    }

    ret = SSL_CTX_set_alpn_protos(
        ctx.get(), reinterpret_cast<const uint8_t*>(kAlpn.data()),
        static_cast<unsigned>(kAlpn.size()));
    if (ret != 0) {
      return nullptr;
    }

    // Set the verify mode in the SSL context
    SSL_CTX_set_verify(ctx.get(), SSL_VERIFY_PEER, verify_cb);

    client_ctx = ctx.release();
    return client_ctx;
  }

  // TLS/ALPN
  static int alpn_select_cb(SSL* ssl,
                            const unsigned char** out,
                            unsigned char* outlen,
                            const unsigned char* in,
                            unsigned int inlen,
                            void* arg) {
    uint8_t* selected = nullptr;
    uint8_t selected_len = 0;
    int ret =
        SSL_select_next_proto(&selected, &selected_len, in, inlen,
                              reinterpret_cast<const uint8_t*>(kAlpn.data()),
                              static_cast<unsigned>(kAlpn.size()));
    if (ret != OPENSSL_NPN_NEGOTIATED) {
      ts_print("[TLS] ALPN no match, ret=%d, peer_offered_len=%u\n", ret,
               inlen);
      return SSL_TLSEXT_ERR_NOACK;
    }

    *out = selected;
    *outlen = selected_len;
    return SSL_TLSEXT_ERR_OK;
  }

  static int verify_cb(int ok, X509_STORE_CTX* store_ctx) {
    const int err = X509_STORE_CTX_get_error(store_ctx);
    const char* err_str = X509_verify_cert_error_string(err);
    const int depth = X509_STORE_CTX_get_error_depth(store_ctx);

    X509* cert = X509_STORE_CTX_get_current_cert(store_ctx);
    X509_NAME* subject_name = cert ? X509_get_subject_name(cert) : nullptr;
    const char* cn_print = "N/A";
    char cn[256];
    const int cn_len = subject_name
                           ? X509_NAME_get_text_by_NID(
                                 subject_name, NID_commonName, cn, sizeof(cn))
                           : -1;
    if (cn_len > 0 && cn_len < static_cast<int>(sizeof(cn))) {
      cn[cn_len] = '\0';
      cn_print = cn;
    } else if (cn_len >= static_cast<int>(sizeof(cn))) {
      cn_print = "<CN too long>";
    }
    ts_print("[TLS] verify cb: ok=%d err=%d (%s) depth=%d cn=%s\n", ok, err,
             err_str, depth, cn_print);

    const auto reject = [&](const char* fmt, ...) -> int {
      char reason[256];
      va_list args;
      va_start(args, fmt);
      vsnprintf(reason, sizeof(reason), fmt, args);
      va_end(args);
      ts_print("[TLS] verify reject: %s (err=%d <%s> depth=%d cn=%s)\n", reason,
               err, err_str, depth, cn_print);
      return 0;
    };

    if (ok) {
      return 1;
    }

    if (depth != 0) {
      return reject("depth != 0");
    }

    switch (err) {
      case X509_V_ERR_DEPTH_ZERO_SELF_SIGNED_CERT:
      case X509_V_ERR_SELF_SIGNED_CERT_IN_CHAIN:
      case X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY:
      case X509_V_ERR_UNABLE_TO_VERIFY_LEAF_SIGNATURE:
        break;
      default:
        return reject("unexpected verify error");
    }

    if (!cert) {
      return reject("no current cert");
    }

    if (!subject_name) {
      return reject("no subject name");
    }

    if (cn_len <= 0) {
      return reject("CN missing");
    } else if (cn_len >= static_cast<int>(sizeof(cn))) {
      return reject("CN too long");
    }

    const std::string_view cn_view(cn, static_cast<size_t>(cn_len));
    if (cn_view != kCertCN) {
      return reject("CN mismatch, got=%s expected=%.*s", cn,
                    static_cast<int>(kCertCN.size()), kCertCN.data());
    }

    const ASN1_TIME* not_before = X509_get0_notBefore(cert);
    const ASN1_TIME* not_after = X509_get0_notAfter(cert);
    if (!not_before || !not_after) {
      return reject("missing notBefore/notAfter");
    }

    const int nb = X509_cmp_current_time(not_before);
    const int na = X509_cmp_current_time(not_after);
    if (nb == 0 || na == 0 || nb > 0 || na < 0) {
      return reject("invalid time window, nb=%d na=%d", nb, na);
    }

    auto pubkey = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>(
        X509_get_pubkey(cert), EVP_PKEY_free);
    if (!pubkey) {
      return reject("no public key");
    }

    const int pkey_type = EVP_PKEY_id(pubkey.get());
    const int pkey_bits = EVP_PKEY_bits(pubkey.get());
    if (pkey_type == EVP_PKEY_RSA) {
      if (pkey_bits < 2048) {
        return reject("weak RSA key, bits=%d", pkey_bits);
      }
    } else if (pkey_type == EVP_PKEY_EC) {
      if (pkey_bits < 256) {
        return reject("weak EC key, bits=%d", pkey_bits);
      }
    } else {
      return reject("unsupported key type=%d bits=%d", pkey_type, pkey_bits);
    }

    if (X509_verify(cert, pubkey.get()) != 1) {
      return reject("certificate signature verify failed");
    }

    return 1;
  }

  // LSQUIC callbacks
  static int packets_out(void* ctx0,
                         const struct lsquic_out_spec* spec,
                         unsigned n) {
    Endpoint* self = static_cast<Endpoint*>(ctx0);
    unsigned sent = 0;
    for (unsigned i = 0; i < n; ++i) {
      size_t total = 0;
      for (size_t j = 0; j < spec[i].iovlen; ++j) {
        total += spec[i].iov[j].iov_len;
      }
      std::vector<unsigned char> buf(total);
      size_t off = 0;
      for (size_t j = 0; j < spec[i].iovlen; ++j) {
        memcpy(buf.data() + off, spec[i].iov[j].iov_base,
               spec[i].iov[j].iov_len);
        off += spec[i].iov[j].iov_len;
      }
      juice_agent_t* agent = static_cast<juice_agent_t*>(
          spec[i].peer_ctx ? spec[i].peer_ctx : self->agent_);
      int r =
          juice_send(agent, reinterpret_cast<const char*>(buf.data()), total);
      if (r == 0) {
        sent++;
      } else {
        break;
      }
    }
    return sent == 0 ? -1 : (int)sent;
  }

  static void on_hsk_done(lsquic_conn_t* c, enum lsquic_hsk_status s) {
    conn_ctx* cc = reinterpret_cast<conn_ctx*>(lsquic_conn_get_ctx(c));
    char who = cc && cc->ep ? cc->ep->name_ : '?';
    if (s == LSQ_HSK_OK) {
      enum lsquic_version ver = lsquic_conn_quic_version(c);
      ts_print(
          "[LSQUIC %c] Handshake done, negotiated version is %s (%s, %d)\n",
          who, get_ver_str(ver), lsquic_ver2str[ver], ver);
      lsquic_conn_make_stream(c);
    } else {
      ts_print("[LSQUIC %c] Handshake failed!\n", who);
    }
  }

  static lsquic_conn_ctx_t* on_new_conn(void* stream_if_ctx, lsquic_conn_t* c) {
    Endpoint* self = static_cast<Endpoint*>(stream_if_ctx);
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
      ts_print("[LSQUIC %c] New connection! local=%s peer=%s\n", self->name_,
               lbuf, pbuf);
    }
    return reinterpret_cast<lsquic_conn_ctx_t*>(new conn_ctx{self});
  }

  static lsquic_stream_ctx_t* on_new_stream(void* stream_if_ctx,
                                            lsquic_stream_t* s) {
    Endpoint* self = static_cast<Endpoint*>(stream_if_ctx);
    stream_ctx* c = new stream_ctx{self};
    self->stream_ = s;
    if (self->is_client_) {
      lsquic_stream_wantwrite(s, 1);
    }
    lsquic_stream_wantread(s, 1);
    ts_print("[LSQUIC %c] new stream=%p\n", self->name_, static_cast<void*>(s));
    return reinterpret_cast<lsquic_stream_ctx_t*>(c);
  }

  static void on_read(lsquic_stream_t* s, lsquic_stream_ctx_t* h) {
    stream_ctx* c = reinterpret_cast<stream_ctx*>(h);
    char buf[4096];
    ssize_t n = lsquic_stream_read(s, buf, sizeof(buf));
    if (n > 0) {
      ts_print("[LSQUIC %c] received: %.*s\n", c->ep->name_, (int)n, buf);
      if (!c->ep->is_client_) {
        const char* reply = "Received Hello World";
        lsquic_stream_write(s, reply, strlen(reply));
        lsquic_stream_flush(s);
        lsquic_stream_wantwrite(s, 0);
      }
    }
  }

  static void on_write(lsquic_stream_t* s, lsquic_stream_ctx_t* h) {
    stream_ctx* c = reinterpret_cast<stream_ctx*>(h);
    if (!c->ep->is_client_) {
      lsquic_stream_wantwrite(s, 0);
      return;
    }
    if (c->ep->stream_ != s) {
      lsquic_stream_wantwrite(s, 0);
      return;
    }
    if (!c->ep->should_send_.load()) {
      lsquic_stream_wantwrite(s, 0);
      return;
    }
    const char* msg = "Hello World";
    ssize_t n = lsquic_stream_write(s, msg, strlen(msg));
    if (n > 0) {
      lsquic_stream_flush(s);
      c->ep->should_send_ = false;
      lsquic_stream_wantwrite(s, 0);
    } else if (n == 0) {
      lsquic_stream_wantwrite(s, 1);
      ts_print("[LSQUIC %c] write would block\n", c->ep->name_);
    }
  }

  static void on_close(lsquic_stream_t* s, lsquic_stream_ctx_t* h) {
    delete reinterpret_cast<stream_ctx*>(h);
  }

  static void on_conn_closed(lsquic_conn_t* c) {
    conn_ctx* cc = reinterpret_cast<conn_ctx*>(lsquic_conn_get_ctx(c));
    if (cc) {
      if (cc->ep) {
        ts_print("[LSQUIC %c] conn closed\n", cc->ep->name_);
      }
      delete cc;
    }
  }

  // UV callbacks
  static void async_pkt_cb(uv_async_t* handle) {
    Endpoint* self = static_cast<Endpoint*>(handle->data);
    if (!self->engine_) {
      return;
    }
    for (;;) {
      std::vector<unsigned char> pkt;
      {
        std::unique_lock<std::mutex> lock(self->pkt_m_);
        if (self->pkt_q_.empty()) {
          break;
        }
        pkt = std::move(self->pkt_q_.front());
        self->pkt_q_.pop_front();
      }
      lsquic_engine_packet_in(
          self->engine_, pkt.data(), pkt.size(),
          reinterpret_cast<const struct sockaddr*>(&self->local_sa_),
          reinterpret_cast<const struct sockaddr*>(&self->remote_sa_),
          self->agent_, 0);
    }
    lsquic_engine_process_conns(self->engine_);
    if (lsquic_engine_has_unsent_packets(self->engine_)) {
      lsquic_engine_send_unsent_packets(self->engine_);
    }
  }

  static void engine_timer_cb(uv_timer_t* handle) {
    Endpoint* self = static_cast<Endpoint*>(handle->data);
    if (!self->engine_) {
      return;
    }
    lsquic_engine_process_conns(self->engine_);
    if (lsquic_engine_has_unsent_packets(self->engine_)) {
      lsquic_engine_send_unsent_packets(self->engine_);
    }

#if USE_EARLIEST_ADV_TICK
    int diff_us;
    unsigned long next_ms = 10;
    if (lsquic_engine_earliest_adv_tick(self->engine_, &diff_us)) {
      if (diff_us <= 0) {
        next_ms = 0;
      } else {
        next_ms = (unsigned long)((diff_us + 999) / 1000);
      }
    }
    uv_timer_start(&self->engine_timer_, engine_timer_cb, next_ms, 0);
#endif
  }

  static void hello_timer_cb(uv_timer_t* handle) {
    Endpoint* self = static_cast<Endpoint*>(handle->data);
    if (self->is_client_ && self->stream_) {
      self->should_send_ = true;
      lsquic_stream_wantwrite(self->stream_, 1);
      ts_print("[LSQUIC %c] schedule send Hello World\n", self->name_);
    }
  }

 private:
  void parse_addr(const char* s, struct sockaddr_in* out) {
    std::string tmp = s ? s : "";
    auto pos = tmp.rfind(':');
    if (pos == std::string::npos) {
      return;
    }

    const std::string host = tmp.substr(0, pos);
    const int port = std::atoi(tmp.c_str() + pos + 1);

    struct sockaddr_in sa = {};
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    inet_pton(AF_INET, host.c_str(), &sa.sin_addr);
    *out = sa;
  }

 private:
  static constexpr struct lsquic_stream_if stream_if = {
      .on_new_conn = on_new_conn,
      .on_conn_closed = on_conn_closed,
      .on_new_stream = on_new_stream,
      .on_read = on_read,
      .on_write = on_write,
      .on_close = on_close,
      .on_hsk_done = on_hsk_done,
  };

  static constexpr std::string_view kAlpn = "\x09quic_test";
  static constexpr std::string_view kCertCN = "CN_quic_test";
  static constexpr std::string_view kCertHost = "HOST_quic_test";

  // Configuration
  char name_;
  int is_client_;
  int port_;
  std::string stun_host_;
  uint16_t stun_port_;

  // Synchronization & State
  std::atomic<bool> completed_;
  std::atomic<bool> should_send_;
  msg_queue* inbox_;
  msg_queue* outbox_;

  // Network / Juice
  juice_agent_t* agent_;
  std::array<char, JUICE_MAX_ADDRESS_STRING_LEN> local_addr_;
  std::array<char, JUICE_MAX_ADDRESS_STRING_LEN> remote_addr_;
  struct sockaddr_in local_sa_;
  struct sockaddr_in remote_sa_;

  // Libuv Loop & Handles
  uv_loop_t* loop_;
  uv_timer_t engine_timer_;
  uv_timer_t hello_timer_;
  uv_async_t async_packet_;

  // Packet Queue
  std::mutex pkt_m_;
  std::deque<std::vector<unsigned char>> pkt_q_;

  // LSQUIC Engine & Objects
  lsquic_engine_t* engine_;
  lsquic_conn_t* conn_;
  lsquic_stream_t* stream_;
};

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

  msg_queue a_to_b;
  msg_queue b_to_a;
  Endpoint a('A', 50001, &a_to_b, &b_to_a, 1, stun_host, stun_port);
  Endpoint b('B', 60001, &b_to_a, &a_to_b, 0, stun_host, stun_port);

  std::thread ta(&Endpoint::run, &a);
  std::thread tb(&Endpoint::run, &b);

  ta.join();
  tb.join();

  lsquic_global_cleanup();
  return 0;
}
