#include <arpa/inet.h>
#include <netinet/in.h>
#include <openssl/ssl.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <vector>
#include "juice/juice.h"
#include "lsquic.h"

#define BUF_SZ 65536

static juice_agent_t* agent1;
static juice_agent_t* agent2;
static lsquic_engine_t* engine1;
static lsquic_engine_t* engine2;

static volatile int completed1 = 0;
static volatile int completed2 = 0;

static struct sockaddr_in a1_local, a1_remote;
static struct sockaddr_in a2_local, a2_remote;

struct peer_ctx {
  juice_agent_t* agent;
};

static int packets_out(void* ctx,
                       const struct lsquic_out_spec* spec,
                       unsigned n) {
  printf("packets_out: %d\n", n);
  struct peer_ctx* p = (struct peer_ctx*)ctx;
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
    int r = juice_send(p->agent, (const char*)buf.data(), total);
    if (r == 0)
      sent++;
    else
      break;
  }
  return sent == 0 ? -1 : (int)sent;
}

static SSL_CTX* server_ctx;
static struct ssl_ctx_st* get_ssl_ctx(void* peer_ctx,
                                      const struct sockaddr* local) {
  if (!server_ctx) {
    server_ctx = SSL_CTX_new(TLS_method());
    if (!server_ctx)
      return NULL;
    SSL_CTX_set_min_proto_version(server_ctx, TLS1_3_VERSION);
    SSL_CTX_set_max_proto_version(server_ctx, TLS1_3_VERSION);
    SSL_CTX_set_default_verify_paths(server_ctx);
  }
  return server_ctx;
}

static lsquic_conn_ctx_t* on_new_conn(void* stream_if_ctx, lsquic_conn_t* c) {
  lsquic_engine_t* eng = lsquic_conn_get_engine(c);
  const char* name =
      (eng == engine1) ? "engine1" : (eng == engine2 ? "engine2" : "unknown");
  printf("New connection established! tid=%p engine=%s\n",
         (void*)pthread_self(), name);
  const struct sockaddr* local;
  const struct sockaddr* peer;
  if (lsquic_conn_get_sockaddr(c, &local, &peer) == 0) {
    char lbuf[128];
    char pbuf[128];
    if (local->sa_family == AF_INET) {
      const struct sockaddr_in* sa4 = (const struct sockaddr_in*)local;
      inet_ntop(AF_INET, &sa4->sin_addr, lbuf, sizeof(lbuf));
      size_t len = strlen(lbuf);
      snprintf(lbuf + len, sizeof(lbuf) - len, ":%hu", ntohs(sa4->sin_port));
    } else if (local->sa_family == AF_INET6) {
      const struct sockaddr_in6* sa6 = (const struct sockaddr_in6*)local;
      inet_ntop(AF_INET6, &sa6->sin6_addr, lbuf, sizeof(lbuf));
      size_t len = strlen(lbuf);
      snprintf(lbuf + len, sizeof(lbuf) - len, ":%hu", ntohs(sa6->sin6_port));
    } else {
      snprintf(lbuf, sizeof(lbuf), "<unknown>");
    }
    if (peer->sa_family == AF_INET) {
      const struct sockaddr_in* sa4 = (const struct sockaddr_in*)peer;
      inet_ntop(AF_INET, &sa4->sin_addr, pbuf, sizeof(pbuf));
      size_t len = strlen(pbuf);
      snprintf(pbuf + len, sizeof(pbuf) - len, ":%hu", ntohs(sa4->sin_port));
    } else if (peer->sa_family == AF_INET6) {
      const struct sockaddr_in6* sa6 = (const struct sockaddr_in6*)peer;
      inet_ntop(AF_INET6, &sa6->sin6_addr, pbuf, sizeof(pbuf));
      size_t len = strlen(pbuf);
      snprintf(pbuf + len, sizeof(pbuf) - len, ":%hu", ntohs(sa6->sin6_port));
    } else {
      snprintf(pbuf, sizeof(pbuf), "<unknown>");
    }
    printf("local=%s peer=%s\n", lbuf, pbuf);
  }
  return NULL;
}

struct stream_ctx {
  int wrote;
};

static lsquic_stream_ctx_t* on_new_stream(void* stream_if_ctx,
                                          lsquic_stream_t* s) {
  struct stream_ctx* ctx = (struct stream_ctx*)malloc(sizeof(*ctx));
  ctx->wrote = 0;
  lsquic_stream_wantwrite(s, 1);
  lsquic_stream_wantread(s, 1);
  return (lsquic_stream_ctx_t*)ctx;
}

static void on_read(lsquic_stream_t* s, lsquic_stream_ctx_t* h) {
  char buf[BUF_SZ];
  ssize_t n = lsquic_stream_read(s, buf, sizeof(buf));
  if (n > 0) {
    fwrite(buf, 1, (size_t)n, stdout);
    fputc('\n', stdout);
  }
}

static void on_write(lsquic_stream_t* s, lsquic_stream_ctx_t* h) {
  struct stream_ctx* ctx = (struct stream_ctx*)h;
  if (ctx->wrote)
    return;
  const char* msg = "Hello World";
  ssize_t n = lsquic_stream_write(s, msg, strlen(msg));
  if (n > 0) {
    lsquic_stream_flush(s);
    lsquic_stream_shutdown(s, 1);
    ctx->wrote = 1;
  }
}

static void on_close(lsquic_stream_t* s, lsquic_stream_ctx_t* h) {
  free(h);
}

static void on_hsk_done(lsquic_conn_t* c, enum lsquic_hsk_status s) {
  if (s == LSQ_HSK_OK) {
    printf("Handshake done!\n");
  } else {
    printf("Handshake failed!\n");
  }
}

static const struct lsquic_stream_if sif = {
    .on_new_conn = on_new_conn,
    .on_goaway_received = NULL,
    .on_conn_closed = NULL,
    .on_new_stream = on_new_stream,
    .on_read = on_read,
    .on_write = on_write,
    .on_close = on_close,
    .on_dg_write = NULL,
    .on_datagram = NULL,
    .on_hsk_done = on_hsk_done,
    .on_new_token = NULL,
    .on_sess_resume_info = NULL,
    .on_reset = NULL,
    .on_conncloseframe_received = NULL,
};

static void parse_addr(const char* s, struct sockaddr_in* out) {
  char tmp[JUICE_MAX_ADDRESS_STRING_LEN];
  strncpy(tmp, s, sizeof(tmp));
  tmp[sizeof(tmp) - 1] = '\0';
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

static void on_state_changed1(juice_agent_t* agent,
                              juice_state_t state,
                              void* user_ptr) {
  if (state == JUICE_STATE_COMPLETED)
    completed1 = 1;
}

static void on_state_changed2(juice_agent_t* agent,
                              juice_state_t state,
                              void* user_ptr) {
  if (state == JUICE_STATE_COMPLETED)
    completed2 = 1;
}

static void on_candidate1(juice_agent_t* agent,
                          const char* sdp,
                          void* user_ptr) {
  printf("Candidate 1: %s\n", sdp);
  juice_add_remote_candidate(agent2, sdp);
}

static void on_candidate2(juice_agent_t* agent,
                          const char* sdp,
                          void* user_ptr) {
  printf("Candidate 2: %s\n", sdp);
  juice_add_remote_candidate(agent1, sdp);
}

static void on_gathering_done1(juice_agent_t* agent, void* user_ptr) {
  printf("Gathering done 1\n");
  juice_set_remote_gathering_done(agent2);
}

static void on_gathering_done2(juice_agent_t* agent, void* user_ptr) {
  printf("Gathering done 2\n");
  juice_set_remote_gathering_done(agent1);
}

static void on_recv1(juice_agent_t* agent,
                     const char* data,
                     size_t size,
                     void* user_ptr) {
  if (!engine1)
    return;
  if (!lsquic_is_valid_hs_packet(engine1, (const unsigned char*)data, size))
    return;
  lsquic_engine_packet_in(engine1, (const unsigned char*)data, size,
                          (const struct sockaddr*)&a1_local,
                          (const struct sockaddr*)&a1_remote, NULL, 0);
}

static void on_recv2(juice_agent_t* agent,
                     const char* data,
                     size_t size,
                     void* user_ptr) {
  if (!engine2)
    return;
  if (!lsquic_is_valid_hs_packet(engine2, (const unsigned char*)data, size))
    return;
  lsquic_engine_packet_in(engine2, (const unsigned char*)data, size,
                          (const struct sockaddr*)&a2_local,
                          (const struct sockaddr*)&a2_remote, NULL, 0);
}

int main() {
  printf("Main thread tid=%p\n", (void*)pthread_self());

  juice_set_log_level(JUICE_LOG_LEVEL_DEBUG);
  lsquic_global_init(LSQUIC_GLOBAL_CLIENT | LSQUIC_GLOBAL_SERVER);

  juice_config_t c1;
  memset(&c1, 0, sizeof(c1));
  c1.stun_server_host = "stun.l.google.com";
  c1.stun_server_port = 19302;
  c1.local_port_range_begin = 50000;
  c1.local_port_range_end = 51000;
  c1.cb_state_changed = on_state_changed1;
  c1.cb_candidate = on_candidate1;
  c1.cb_gathering_done = on_gathering_done1;
  c1.cb_recv = on_recv1;
  agent1 = juice_create(&c1);

  juice_config_t c2;
  memset(&c2, 0, sizeof(c2));
  c2.stun_server_host = "stun.l.google.com";
  c2.stun_server_port = 19302;
  c2.local_port_range_begin = 60000;
  c2.local_port_range_end = 61000;
  c2.cb_state_changed = on_state_changed2;
  c2.cb_candidate = on_candidate2;
  c2.cb_gathering_done = on_gathering_done2;
  c2.cb_recv = on_recv2;
  agent2 = juice_create(&c2);

  char sdp1[JUICE_MAX_SDP_STRING_LEN];
  juice_get_local_description(agent1, sdp1, sizeof(sdp1));
  juice_set_remote_description(agent2, sdp1);

  char sdp2[JUICE_MAX_SDP_STRING_LEN];
  juice_get_local_description(agent2, sdp2, sizeof(sdp2));
  juice_set_remote_description(agent1, sdp2);

  juice_gather_candidates(agent1);
  juice_gather_candidates(agent2);

  for (int i = 0; i < 60 && (!completed1 || !completed2); ++i) {
    usleep(100000);
  }

  printf("\n");

  // Retrieve candidates
  char local[JUICE_MAX_CANDIDATE_SDP_STRING_LEN];
  char remote[JUICE_MAX_CANDIDATE_SDP_STRING_LEN];

  int ret = juice_get_selected_candidates(
      agent1, local, JUICE_MAX_CANDIDATE_SDP_STRING_LEN, remote,
      JUICE_MAX_CANDIDATE_SDP_STRING_LEN);
  if (ret == 0) {
    printf("Local candidate  1: %s\n", local);
    printf("Remote candidate 1: %s\n", remote);
  }

  ret = juice_get_selected_candidates(
      agent2, local, JUICE_MAX_CANDIDATE_SDP_STRING_LEN, remote,
      JUICE_MAX_CANDIDATE_SDP_STRING_LEN);
  if (ret == 0) {
    printf("Local candidate  2: %s\n", local);
    printf("Remote candidate 2: %s\n", remote);
  }

  // Retrieve addresses
  char localAddr[JUICE_MAX_ADDRESS_STRING_LEN];
  char remoteAddr[JUICE_MAX_ADDRESS_STRING_LEN];

  ret = juice_get_selected_addresses(agent1, localAddr,
                                     JUICE_MAX_ADDRESS_STRING_LEN, remoteAddr,
                                     JUICE_MAX_ADDRESS_STRING_LEN);
  if (ret == 0) {
    printf("Local address  1: %s\n", localAddr);
    printf("Remote address 1: %s\n", remoteAddr);
    parse_addr(localAddr, &a1_local);
    parse_addr(remoteAddr, &a1_remote);
  }
  ret = juice_get_selected_addresses(agent2, localAddr,
                                     JUICE_MAX_ADDRESS_STRING_LEN, remoteAddr,
                                     JUICE_MAX_ADDRESS_STRING_LEN);
  if (ret == 0) {
    printf("Local address  2: %s\n", localAddr);
    printf("Remote address 2: %s\n", remoteAddr);
    parse_addr(localAddr, &a2_local);
    parse_addr(remoteAddr, &a2_remote);
  }

  printf("\n");

  struct peer_ctx p1 = {.agent = agent1};
  struct peer_ctx p2 = {.agent = agent2};

  struct lsquic_engine_settings se1;
  lsquic_engine_init_settings(&se1, 0);
  se1.es_versions = LSQUIC_IETF_VERSIONS;
  struct lsquic_engine_api api1 = {0};
  api1.ea_settings = &se1;
  api1.ea_stream_if = &sif;
  api1.ea_packets_out = packets_out;
  api1.ea_packets_out_ctx = &p1;
  api1.ea_get_ssl_ctx = get_ssl_ctx;
  engine1 = lsquic_engine_new(0, &api1);

  struct lsquic_engine_settings se2;
  lsquic_engine_init_settings(&se2, LSENG_SERVER);
  se2.es_versions = LSQUIC_IETF_VERSIONS;
  struct lsquic_engine_api api2 = {0};
  api2.ea_settings = &se2;
  api2.ea_stream_if = &sif;
  api2.ea_packets_out = packets_out;
  api2.ea_packets_out_ctx = &p2;
  api2.ea_get_ssl_ctx = get_ssl_ctx;
  engine2 = lsquic_engine_new(LSENG_SERVER, &api2);

  lsquic_conn_t* conn = lsquic_engine_connect(
      engine1, N_LSQVER, (const struct sockaddr*)&a1_local,
      (const struct sockaddr*)&a1_remote, NULL, NULL, NULL, 0, NULL, 0, NULL,
      0);
  if (conn == NULL) {
    printf("Failed to connect!\n");
    return -1;
  }

  int done = 0;
  for (int i = 0; i < 200 && !done; ++i) {
    lsquic_engine_process_conns(engine1);
    // lsquic_engine_process_conns(engine2);
    if (lsquic_engine_has_unsent_packets(engine1))
      lsquic_engine_send_unsent_packets(engine1);
    // if (lsquic_engine_has_unsent_packets(engine2))
    //   lsquic_engine_send_unsent_packets(engine2);
    // if (!conn)
    //   break;
    char err[128];
    enum LSQUIC_CONN_STATUS st = lsquic_conn_status(conn, err, sizeof(err));
    if (st == LSCONN_ST_CLOSED || st == LSCONN_ST_TIMED_OUT ||
        st == LSCONN_ST_ERROR)
      done = 1;
    usleep(10000);
  }

  lsquic_engine_destroy(engine1);
  lsquic_engine_destroy(engine2);
  juice_destroy(agent1);
  juice_destroy(agent2);
  lsquic_global_cleanup();
  return 0;
}
