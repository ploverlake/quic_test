#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct pt_session pt_session_t;

typedef enum {
  PT_ROLE_CLIENT = 0,
  PT_ROLE_SERVER = 1,
} pt_role_t;

typedef struct {
  const char* stun_host;
  int stun_port;
  int local_port_begin;
  int local_port_end;
  pt_role_t role;
  const char* sni;
  const char* cert_file;
  const char* key_file;
  const char* peer_fp_sha256_hex;
} pt_config_t;

typedef void (*pt_on_candidate_fn)(pt_session_t*, const char* sdp, void*);
typedef void (*pt_on_gathering_done_fn)(pt_session_t*, void*);
typedef void (*pt_on_ice_state_fn)(pt_session_t*, int state, void*);
typedef void (*pt_on_punch_result_fn)(pt_session_t*, int success, void*);
typedef void (*pt_on_connected_fn)(pt_session_t*, void*);
typedef void (*pt_on_stream_open_fn)(pt_session_t*,
                                     unsigned long long stream_id,
                                     void*);
typedef void (*pt_on_stream_read_fn)(pt_session_t*,
                                     unsigned long long stream_id,
                                     const void* data,
                                     size_t len,
                                     void*);
typedef void (*pt_on_stream_close_fn)(pt_session_t*,
                                      unsigned long long stream_id,
                                      void*);

typedef struct {
  pt_on_candidate_fn on_candidate;
  pt_on_gathering_done_fn on_gathering_done;
  pt_on_ice_state_fn on_ice_state;
  pt_on_punch_result_fn on_punch_result;
  pt_on_connected_fn on_connected;
  pt_on_stream_open_fn on_stream_open;
  pt_on_stream_read_fn on_stream_read;
  pt_on_stream_close_fn on_stream_close;
  void* user_ptr;
} pt_callbacks_t;

int pt_session_create(const pt_config_t* cfg,
                      const pt_callbacks_t* cbs,
                      pt_session_t** out);
int pt_session_start(pt_session_t*);
int pt_get_local_description(pt_session_t*, char* buf, size_t buf_len);
int pt_set_remote_description(pt_session_t*, const char* sdp);
int pt_add_remote_candidate(pt_session_t*, const char* sdp);
int pt_set_remote_gathering_done(pt_session_t*);
int pt_connect(pt_session_t*);
int pt_open_stream(pt_session_t*);
long long pt_stream_write(pt_session_t*,
                          unsigned long long stream_id,
                          const void* data,
                          size_t len);
int pt_stream_close(pt_session_t*, unsigned long long stream_id);
int pt_session_destroy(pt_session_t*);
int pt_get_local_cert_fp_sha256(pt_session_t*, char* buf, size_t buf_len);

#ifdef __cplusplus
}
#endif
