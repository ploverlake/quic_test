#include <arpa/inet.h>
#include <netinet/in.h>
#include <openssl/evp.h>
#include <openssl/sha.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <atomic>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>
#include "p2p_transport/p2p_transport.h"
#include "juice/juice.h"
#include "lsquic.h"

struct pt_session {
  juice_agent_t* agent;
  lsquic_engine_t* engine;
  pt_callbacks_t cbs;
  pt_config_t cfg;
  SSL_CTX* ssl_ctx;
  std::thread th;
  std::atomic<bool> running;
  std::atomic<int> ice_completed;
  struct sockaddr_in local;
  struct sockaddr_in remote;
  std::mutex mtx;
  std::unordered_map<unsigned long long, lsquic_stream_t*> id_to_stream;
  std::unordered_map<lsquic_stream_t*, unsigned long long> stream_to_id;
  unsigned long long next_id;
  lsquic_conn_t* conn;
  std::string local_cert_fp_hex;
};

static std::atomic<int> g_init{0};
static std::atomic<int> g_ref{0};

static void parse_addr(const char* s, struct sockaddr_in* out) {
  char tmp[JUICE_MAX_ADDRESS_STRING_LEN];
  size_t n = strnlen(s, sizeof(tmp) - 1);
  memcpy(tmp, s, n);
  tmp[n] = '\0';
  char* colon = strrchr(tmp, ':');
  if (!colon)
    return;
  *colon = '\0';
  int port = atoi(colon + 1);
  memset(out, 0, sizeof(*out));
  out->sin_family = AF_INET;
  out->sin_port = htons((uint16_t)port);
  inet_pton(AF_INET, tmp, &out->sin_addr);
}

static int packets_out(void* ctx,
                       const struct lsquic_out_spec* spec,
                       unsigned n) {
  pt_session* s = (pt_session*)ctx;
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
    int r = juice_send(s->agent, (const char*)buf.data(), total);
    if (r == 0)
      sent++;
    else
      break;
  }
  return sent == 0 ? -1 : (int)sent;
}

static SSL_CTX* get_ssl_ctx(void* peer_ctx, const struct sockaddr* local) {
  pt_session* s = (pt_session*)peer_ctx;
  return s->ssl_ctx;
}

static int verify_cert(void* verify_ctx, struct stack_st_X509* chain) {
  pt_session* s = (pt_session*)verify_ctx;
  if (!chain)
    return s->cfg.peer_fp_sha256_hex ? -1 : 0;
  if (!s->cfg.peer_fp_sha256_hex)
    return 0;
  int n = sk_X509_num(chain);
  if (n <= 0)
    return -1;
  X509* cert = sk_X509_value(chain, 0);
  unsigned char md[SHA256_DIGEST_LENGTH];
  unsigned int len = 0;
  if (!X509_digest(cert, EVP_sha256(), md, &len) || len != SHA256_DIGEST_LENGTH)
    return -1;
  char hex[SHA256_DIGEST_LENGTH * 2 + 1];
  for (unsigned i = 0; i < SHA256_DIGEST_LENGTH; ++i) {
    static const char* hexd = "0123456789abcdef";
    hex[i * 2] = hexd[(md[i] >> 4) & 0xF];
    hex[i * 2 + 1] = hexd[md[i] & 0xF];
  }
  hex[SHA256_DIGEST_LENGTH * 2] = '\0';
  const char* expect = s->cfg.peer_fp_sha256_hex;
  size_t elen = strlen(expect);
  if (elen != SHA256_DIGEST_LENGTH * 2)
    return -1;
  for (size_t i = 0; i < elen; ++i) {
    char c = expect[i];
    if (c >= 'A' && c <= 'F')
      c = (char)(c - 'A' + 'a');
    if (hex[i] != c)
      return -1;
  }
  return 0;
}

static lsquic_conn_ctx_t* on_new_conn(void* stream_if_ctx, lsquic_conn_t* c) {
  pt_session* s = (pt_session*)stream_if_ctx;
  s->conn = c;
  return (lsquic_conn_ctx_t*)s;
}

struct stream_ctx {
  int wrote;
};

static lsquic_stream_ctx_t* on_new_stream(void* stream_if_ctx,
                                          lsquic_stream_t* st) {
  pt_session* s = (pt_session*)stream_if_ctx;
  stream_ctx* ctx = (stream_ctx*)malloc(sizeof(*ctx));
  ctx->wrote = 0;
  lsquic_stream_wantread(st, 1);
  unsigned long long id;
  {
    std::lock_guard<std::mutex> lk(s->mtx);
    id = ++s->next_id;
    s->id_to_stream[id] = st;
    s->stream_to_id[st] = id;
  }
  if (s->cbs.on_stream_open)
    s->cbs.on_stream_open(s, id, s->cbs.user_ptr);
  return (lsquic_stream_ctx_t*)ctx;
}

static void on_read(lsquic_stream_t* st, lsquic_stream_ctx_t* h) {
  pt_session* s = (pt_session*)lsquic_conn_get_ctx(lsquic_stream_conn(st));
  char buf[65536];
  ssize_t n = lsquic_stream_read(st, buf, sizeof(buf));
  if (n > 0) {
    unsigned long long id;
    {
      std::lock_guard<std::mutex> lk(s->mtx);
      id = s->stream_to_id[st];
    }
    if (s->cbs.on_stream_read)
      s->cbs.on_stream_read(s, id, buf, (size_t)n, s->cbs.user_ptr);
  }
}

static void on_write(lsquic_stream_t* st, lsquic_stream_ctx_t* h) {}

static void on_close(lsquic_stream_t* st, lsquic_stream_ctx_t* h) {
  pt_session* s = (pt_session*)lsquic_conn_get_ctx(lsquic_stream_conn(st));
  unsigned long long id = 0;
  {
    std::lock_guard<std::mutex> lk(s->mtx);
    auto it = s->stream_to_id.find(st);
    if (it != s->stream_to_id.end()) {
      id = it->second;
      s->stream_to_id.erase(it);
      s->id_to_stream.erase(id);
    }
  }
  if (s->cbs.on_stream_close)
    s->cbs.on_stream_close(s, id, s->cbs.user_ptr);
  free(h);
}

static void on_hsk_done(lsquic_conn_t* c, enum lsquic_hsk_status st) {
  pt_session* s = (pt_session*)lsquic_conn_get_ctx(c);
  if (st == LSQ_HSK_OK) {
    if (s->cbs.on_connected)
      s->cbs.on_connected(s, s->cbs.user_ptr);
  }
}

static const struct lsquic_stream_if sif = {
    on_new_conn, NULL, NULL,        on_new_stream, on_read, on_write, on_close,
    NULL,        NULL, on_hsk_done, NULL,          NULL,    NULL,     NULL,
};

static void on_state_changed(juice_agent_t* agent,
                             juice_state_t state,
                             void* user_ptr) {
  pt_session* s = (pt_session*)user_ptr;
  if (s->cbs.on_ice_state)
    s->cbs.on_ice_state(s, (int)state, s->cbs.user_ptr);
  if (state == JUICE_STATE_COMPLETED)
    s->ice_completed = 1;
  if (s->cbs.on_punch_result) {
    int ok = (state == JUICE_STATE_COMPLETED) ? 1 : 0;
    if (state == JUICE_STATE_FAILED || state == JUICE_STATE_COMPLETED)
      s->cbs.on_punch_result(s, ok, s->cbs.user_ptr);
  }
}

static void on_candidate(juice_agent_t* agent,
                         const char* sdp,
                         void* user_ptr) {
  pt_session* s = (pt_session*)user_ptr;
  if (s->cbs.on_candidate)
    s->cbs.on_candidate(s, sdp, s->cbs.user_ptr);
}

static void on_gathering_done(juice_agent_t* agent, void* user_ptr) {
  pt_session* s = (pt_session*)user_ptr;
  if (s->cbs.on_gathering_done)
    s->cbs.on_gathering_done(s, s->cbs.user_ptr);
}

static void on_recv(juice_agent_t* agent,
                    const char* data,
                    size_t size,
                    void* user_ptr) {
  pt_session* s = (pt_session*)user_ptr;
  if (!s->engine)
    return;
  lsquic_engine_packet_in(s->engine, (const unsigned char*)data, size,
                          (const struct sockaddr*)&s->local,
                          (const struct sockaddr*)&s->remote, NULL, 0);
}

static void engine_loop(pt_session* s) {
  while (s->running) {
    if (s->engine) {
      lsquic_engine_process_conns(s->engine);
      if (lsquic_engine_has_unsent_packets(s->engine))
        lsquic_engine_send_unsent_packets(s->engine);
    }
    usleep(10000);
  }
}

int pt_session_create(const pt_config_t* cfg,
                      const pt_callbacks_t* cbs,
                      pt_session_t** out) {
  pt_session* s = new pt_session();
  memset(s, 0, sizeof(*s));
  s->agent = NULL;
  s->engine = NULL;
  s->ssl_ctx = NULL;
  s->running = false;
  s->ice_completed = 0;
  s->next_id = 0;
  s->conn = NULL;
  s->cfg = *cfg;
  s->cbs = *cbs;
  *out = s;
  return 0;
}

int pt_session_start(pt_session_t* session) {
  pt_session* s = session;
  if (g_init == 0) {
    lsquic_global_init(LSQUIC_GLOBAL_CLIENT | LSQUIC_GLOBAL_SERVER);
    g_init = 1;
  }
  g_ref++;
  juice_config_t jc;
  memset(&jc, 0, sizeof(jc));
  jc.stun_server_host = s->cfg.stun_host;
  jc.stun_server_port = s->cfg.stun_port;
  jc.local_port_range_begin = s->cfg.local_port_begin;
  jc.local_port_range_end = s->cfg.local_port_end;
  jc.cb_state_changed = on_state_changed;
  jc.cb_candidate = on_candidate;
  jc.cb_gathering_done = on_gathering_done;
  jc.cb_recv = on_recv;
  jc.user_ptr = s;
  s->agent = juice_create(&jc);
  if (!s->agent)
    return -1;

  s->ssl_ctx = SSL_CTX_new(TLS_method());
  if (!s->ssl_ctx)
    return -2;
  SSL_CTX_set_min_proto_version(s->ssl_ctx, TLS1_3_VERSION);
  SSL_CTX_set_max_proto_version(s->ssl_ctx, TLS1_3_VERSION);
  SSL_CTX_set_default_verify_paths(s->ssl_ctx);
  if (s->cfg.role == PT_ROLE_SERVER) {
    if (s->cfg.cert_file && s->cfg.key_file) {
      if (SSL_CTX_use_certificate_chain_file(s->ssl_ctx, s->cfg.cert_file) != 1)
        return -3;
      if (SSL_CTX_use_PrivateKey_file(s->ssl_ctx, s->cfg.key_file,
                                      SSL_FILETYPE_PEM) != 1)
        return -4;
    } else {
      EVP_PKEY* pkey = NULL;
      X509* cert = NULL;
      if (gen_self_signed(&pkey, &cert, s->cfg.sni) != 0)
        return -3;
      if (SSL_CTX_use_certificate(s->ssl_ctx, cert) != 1) {
        X509_free(cert);
        EVP_PKEY_free(pkey);
        return -3;
      }
      if (SSL_CTX_use_PrivateKey(s->ssl_ctx, pkey) != 1) {
        X509_free(cert);
        EVP_PKEY_free(pkey);
        return -4;
      }
      fp_sha256_hex_from_cert(cert, s->local_cert_fp_hex);
      X509_free(cert);
      EVP_PKEY_free(pkey);
    }
  }

  s->running = true;
  s->th = std::thread(engine_loop, s);
  juice_gather_candidates(s->agent);
  return 0;
}

int pt_get_local_description(pt_session_t* session, char* buf, size_t buf_len) {
  pt_session* s = session;
  return juice_get_local_description(s->agent, buf, buf_len);
}

int pt_set_remote_description(pt_session_t* session, const char* sdp) {
  pt_session* s = session;
  return juice_set_remote_description(s->agent, sdp);
}

int pt_add_remote_candidate(pt_session_t* session, const char* sdp) {
  pt_session* s = session;
  return juice_add_remote_candidate(s->agent, sdp);
}

int pt_set_remote_gathering_done(pt_session_t* session) {
  pt_session* s = session;
  juice_set_remote_gathering_done(s->agent);
  return 0;
}

static int update_selected_addrs(pt_session* s) {
  char localAddr[JUICE_MAX_ADDRESS_STRING_LEN];
  char remoteAddr[JUICE_MAX_ADDRESS_STRING_LEN];
  int ret = juice_get_selected_addresses(s->agent, localAddr, sizeof(localAddr),
                                         remoteAddr, sizeof(remoteAddr));
  if (ret != 0)
    return ret;
  parse_addr(localAddr, &s->local);
  parse_addr(remoteAddr, &s->remote);
  return 0;
}

int pt_connect(pt_session_t* session) {
  pt_session* s = session;
  lsquic_engine_settings es;
  int flags = s->cfg.role == PT_ROLE_SERVER ? LSENG_SERVER : 0;
  lsquic_engine_init_settings(&es, flags);
  es.es_versions = LSQUIC_IETF_VERSIONS;
  lsquic_engine_api api;
  memset(&api, 0, sizeof(api));
  api.ea_settings = &es;
  api.ea_stream_if = &sif;
  api.ea_packets_out = packets_out;
  api.ea_packets_out_ctx = s;
  api.ea_get_ssl_ctx = get_ssl_ctx;
  api.ea_verify_cert = verify_cert;
  api.ea_verify_ctx = s;
  api.ea_stream_if_ctx = s;
  s->engine = lsquic_engine_new(flags, &api);
  if (!s->engine)
    return -1;
  if (update_selected_addrs(s) != 0)
    return -2;
  if (s->cfg.role == PT_ROLE_CLIENT) {
    s->conn = lsquic_engine_connect(
        s->engine, N_LSQVER, (const struct sockaddr*)&s->local,
        (const struct sockaddr*)&s->remote, NULL, (lsquic_conn_ctx_t*)s,
        s->cfg.sni, 0, NULL, 0, NULL, 0);
    if (!s->conn)
      return -3;
  }
  return 0;
}

int pt_open_stream(pt_session_t* session) {
  pt_session* s = session;
  if (!s->conn)
    return -1;
  lsquic_conn_make_stream(s->conn);
  return 0;
}

long long pt_stream_write(pt_session_t* session,
                          unsigned long long stream_id,
                          const void* data,
                          size_t len) {
  pt_session* s = session;
  lsquic_stream_t* st = NULL;
  {
    std::lock_guard<std::mutex> lk(s->mtx);
    auto it = s->id_to_stream.find(stream_id);
    if (it != s->id_to_stream.end())
      st = it->second;
  }
  if (!st)
    return -1;
  ssize_t n = lsquic_stream_write(st, data, len);
  if (n > 0)
    lsquic_stream_flush(st);
  return (long long)n;
}

int pt_stream_close(pt_session_t* session, unsigned long long stream_id) {
  pt_session* s = session;
  lsquic_stream_t* st = NULL;
  {
    std::lock_guard<std::mutex> lk(s->mtx);
    auto it = s->id_to_stream.find(stream_id);
    if (it != s->id_to_stream.end())
      st = it->second;
  }
  if (!st)
    return -1;
  lsquic_stream_shutdown(st, 1);
  return 0;
}

int pt_session_destroy(pt_session_t* session) {
  pt_session* s = session;
  s->running = false;
  if (s->th.joinable())
    s->th.join();
  if (s->engine)
    lsquic_engine_destroy(s->engine);
  if (s->agent)
    juice_destroy(s->agent);
  if (s->ssl_ctx)
    SSL_CTX_free(s->ssl_ctx);
  int r = --g_ref;
  if (r == 0 && g_init == 1) {
    lsquic_global_cleanup();
    g_init = 0;
  }
  delete s;
  return 0;
}

int pt_get_local_cert_fp_sha256(pt_session_t* session,
                                char* buf,
                                size_t buf_len) {
  pt_session* s = session;
  if (!s->ssl_ctx || !buf || buf_len == 0)
    return -1;
  if (!s->local_cert_fp_hex.empty()) {
    if (s->local_cert_fp_hex.size() + 1 > buf_len)
      return -1;
    memcpy(buf, s->local_cert_fp_hex.c_str(), s->local_cert_fp_hex.size() + 1);
    return 0;
  }
  X509* cert = SSL_CTX_get0_certificate(s->ssl_ctx);
  if (!cert)
    return -1;
  std::string h;
  if (fp_sha256_hex_from_cert(cert, h) != 0)
    return -1;
  if (h.size() + 1 > buf_len)
    return -1;
  memcpy(buf, h.c_str(), h.size() + 1);
  return 0;
}
static int gen_self_signed(EVP_PKEY** out_pkey,
                           X509** out_cert,
                           const char* cn) {
  EVP_PKEY_CTX* pctx = EVP_PKEY_CTX_new_id(EVP_PKEY_RSA, NULL);
  if (!pctx)
    return -1;
  if (EVP_PKEY_keygen_init(pctx) != 1) {
    EVP_PKEY_CTX_free(pctx);
    return -1;
  }
  if (EVP_PKEY_CTX_set_rsa_keygen_bits(pctx, 2048) != 1) {
    EVP_PKEY_CTX_free(pctx);
    return -1;
  }
  EVP_PKEY* pkey = NULL;
  if (EVP_PKEY_keygen(pctx, &pkey) != 1) {
    EVP_PKEY_CTX_free(pctx);
    return -1;
  }
  EVP_PKEY_CTX_free(pctx);
  X509* x = X509_new();
  if (!x) {
    EVP_PKEY_free(pkey);
    return -1;
  }
  X509_set_version(x, 2);
  ASN1_INTEGER_set(X509_get_serialNumber(x), 1);
  X509_gmtime_adj(X509_get_notBefore(x), 0);
  X509_gmtime_adj(X509_get_notAfter(x), 365 * 24 * 60 * 60);
  X509_NAME* name = X509_NAME_new();
  if (!name) {
    X509_free(x);
    EVP_PKEY_free(pkey);
    return -1;
  }
  const char* cnv = cn ? cn : "p2p";
  X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
                             (const unsigned char*)cnv, -1, -1, 0);
  X509_set_subject_name(x, name);
  X509_set_issuer_name(x, name);
  X509_NAME_free(name);
  X509_set_pubkey(x, pkey);
  if (X509_sign(x, pkey, EVP_sha256()) == 0) {
    X509_free(x);
    EVP_PKEY_free(pkey);
    return -1;
  }
  *out_pkey = pkey;
  *out_cert = x;
  return 0;
}

static int fp_sha256_hex_from_cert(X509* cert, std::string& out) {
  unsigned char md[SHA256_DIGEST_LENGTH];
  unsigned int len = 0;
  if (!cert)
    return -1;
  if (!X509_digest(cert, EVP_sha256(), md, &len) || len != SHA256_DIGEST_LENGTH)
    return -1;
  char hex[SHA256_DIGEST_LENGTH * 2 + 1];
  for (unsigned i = 0; i < SHA256_DIGEST_LENGTH; ++i) {
    static const char* hexd = "0123456789abcdef";
    hex[i * 2] = hexd[(md[i] >> 4) & 0xF];
    hex[i * 2 + 1] = hexd[md[i] & 0xF];
  }
  hex[SHA256_DIGEST_LENGTH * 2] = '\0';
  out.assign(hex);
  return 0;
}
