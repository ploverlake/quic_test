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
  std::vector<std::string> files;
  size_t next;
  std::map<unsigned long long, std::string> sid_to_file;
  int connected;
  int punch;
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
static void on_punch(pt_session_t* s, int ok, void* u) {
  Ctx* ctx = (Ctx*)u;
  ctx->punch = ok;
}
static void on_connected(pt_session_t* s, void* u) {
  Ctx* ctx = (Ctx*)u;
  ctx->connected = 1;
  for (size_t i = ctx->next; i < ctx->files.size(); ++i)
    pt_open_stream(s);
}
static void on_stream_open(pt_session_t* s, unsigned long long sid, void* u) {
  Ctx* ctx = (Ctx*)u;
  if (ctx->next >= ctx->files.size())
    return;
  ctx->sid_to_file[sid] = ctx->files[ctx->next++];
  const std::string& path = ctx->sid_to_file[sid];
  FILE* fp = fopen(path.c_str(), "rb");
  if (!fp)
    return;
  unsigned char buf[65536];
  for (;;) {
    size_t n = fread(buf, 1, sizeof(buf), fp);
    if (n == 0)
      break;
    long long w = pt_stream_write(s, sid, buf, n);
    if (w <= 0)
      break;
  }
  fclose(fp);
  pt_stream_close(s, sid);
}
static void on_stream_read(pt_session_t* s,
                           unsigned long long sid,
                           const void* d,
                           size_t n,
                           void* u) {}
static void on_stream_close(pt_session_t* s, unsigned long long sid, void* u) {}

int main(int argc, char** argv) {
  const char* stun = "stun.l.google.com";
  int sport = 19302;
  const char* remote_sdp = NULL;
  std::vector<std::string> rcands;
  std::vector<std::string> files;
  for (int i = 1; i < argc; ++i) {
    if (!strcmp(argv[i], "--stun") && i + 1 < argc)
      stun = argv[++i];
    else if (!strcmp(argv[i], "--stun-port") && i + 1 < argc)
      sport = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--remote-sdp") && i + 1 < argc)
      remote_sdp = argv[++i];
    else if (!strcmp(argv[i], "--rcand") && i + 1 < argc)
      rcands.push_back(argv[++i]);
    else if (!strcmp(argv[i], "--peer-fp") && i + 1 < argc) {
      // sha256 hex fingerprint of peer cert
      setenv("PT_PEER_FP", argv[++i], 1);
    } else
      files.push_back(argv[i]);
  }
  Ctx ctx{};
  ctx.next = 0;
  ctx.connected = 0;
  ctx.punch = 0;
  ctx.files = files;

  pt_config_t cfg{};
  cfg.stun_host = stun;
  cfg.stun_port = sport;
  cfg.local_port_begin = 50000;
  cfg.local_port_end = 51000;
  cfg.role = PT_ROLE_CLIENT;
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

  if (remote_sdp)
    pt_set_remote_description(ctx.s, remote_sdp);
  for (auto& c : rcands)
    pt_add_remote_candidate(ctx.s, c.c_str());
  pt_set_remote_gathering_done(ctx.s);

  pt_connect(ctx.s);

  for (int i = 0; i < 120; ++i) {
    if (ctx.connected && ctx.next >= ctx.files.size())
      break;
    usleep(200000);
  }
  pt_session_destroy(ctx.s);
  return 0;
}
