#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <map>
#include <string>
#include <vector>
#include "p2p_transport/p2p_transport.h"

struct Ctx {
  pt_session_t* s;
  std::map<unsigned long long, FILE*> files;
};

static void on_candidate(pt_session_t* s, const char* c, void* u) {
  printf("CANDIDATE %s\n", c);
}
static void on_gdone(pt_session_t* s, void* u) {
  printf("GATHERING_DONE\n");
}
static void on_icestate(pt_session_t* s, int st, void* u) {
  printf("ICE_STATE %d\n", st);
}
static void on_punch(pt_session_t* s, int ok, void* u) {}
static void on_connected(pt_session_t* s, void* u) {}
static void on_stream_open(pt_session_t* s, unsigned long long sid, void* u) {
  Ctx* ctx = (Ctx*)u;
  char name[64];
  snprintf(name, sizeof(name), "recv_%llu.bin", sid);
  FILE* fp = fopen(name, "wb");
  if (!fp)
    return;
  ctx->files[sid] = fp;
}
static void on_stream_read(pt_session_t* s,
                           unsigned long long sid,
                           const void* d,
                           size_t n,
                           void* u) {
  Ctx* ctx = (Ctx*)u;
  auto it = ctx->files.find(sid);
  if (it == ctx->files.end())
    return;
  fwrite(d, 1, n, it->second);
}
static void on_stream_close(pt_session_t* s, unsigned long long sid, void* u) {
  Ctx* ctx = (Ctx*)u;
  auto it = ctx->files.find(sid);
  if (it != ctx->files.end()) {
    fclose(it->second);
    ctx->files.erase(it);
  }
}

int main(int argc, char** argv) {
  const char* stun = "stun.l.google.com";
  int sport = 19302;
  const char* remote_sdp = NULL;
  const char* cert = NULL;
  const char* key = NULL;
  std::vector<std::string> rcands;
  for (int i = 1; i < argc; ++i) {
    if (!strcmp(argv[i], "--stun") && i + 1 < argc)
      stun = argv[++i];
    else if (!strcmp(argv[i], "--stun-port") && i + 1 < argc)
      sport = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--remote-sdp") && i + 1 < argc)
      remote_sdp = argv[++i];
    else if (!strcmp(argv[i], "--rcand") && i + 1 < argc)
      rcands.push_back(argv[++i]);
    else if (!strcmp(argv[i], "--cert") && i + 1 < argc)
      cert = argv[++i];
    else if (!strcmp(argv[i], "--key") && i + 1 < argc)
      key = argv[++i];
    else if (!strcmp(argv[i], "--peer-fp") && i + 1 < argc)
      setenv("PT_PEER_FP", argv[++i], 1);
  }

  Ctx ctx{};

  pt_config_t cfg{};
  cfg.stun_host = stun;
  cfg.stun_port = sport;
  cfg.local_port_begin = 60000;
  cfg.local_port_end = 61000;
  cfg.role = PT_ROLE_SERVER;
  cfg.cert_file = cert;
  cfg.key_file = key;
  const char* fp = getenv("PT_PEER_FP");
  cfg.peer_fp_sha256_hex = fp;

  pt_callbacks_t cbs{};
  cbs.on_candidate = on_candidate;
  cbs.on_gathering_done = on_gdone;
  cbs.on_ice_state = on_icestate;
  cbs.on_punch_result = on_punch;
  cbs.on_connected = on_connected;
  cbs.on_stream_open = on_stream_open;
  cbs.on_stream_read = on_stream_read;
  cbs.on_stream_close = on_stream_close;
  cbs.user_ptr = &ctx;

  pt_session_create(&cfg, &cbs, &ctx.s);
  pt_session_start(ctx.s);

  char sdp[2048];
  pt_get_local_description(ctx.s, sdp, sizeof(sdp));
  printf("LOCAL_SDP %s\n", sdp);
  char fpbuf[65];
  if (pt_get_local_cert_fp_sha256(ctx.s, fpbuf, sizeof(fpbuf)) == 0) {
    printf("LOCAL_CERT_FP_SHA256 %s\n", fpbuf);
  }

  if (remote_sdp)
    pt_set_remote_description(ctx.s, remote_sdp);
  for (auto& c : rcands)
    pt_add_remote_candidate(ctx.s, c.c_str());
  pt_set_remote_gathering_done(ctx.s);

  for (int i = 0; i < 300; ++i)
    usleep(200000);
  pt_session_destroy(ctx.s);
  return 0;
}
