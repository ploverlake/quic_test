include_guard(GLOBAL)

# lsquic
set(LSQUIC_SHARED_LIB OFF CACHE BOOL "Build lsquic static library" FORCE)
set(LSQUIC_TESTS OFF CACHE BOOL "Disable lsquic unit tests" FORCE)
set(LSQUIC_BIN OFF CACHE BOOL "Do not build example binaries of lsquic" FORCE)

# libjuice
set(NO_TESTS ON CACHE BOOL "Disable libjuice tests" FORCE)

# libuv
set(LIBUV_BUILD_SHARED OFF CACHE BOOL "Build libuv static library" FORCE)

# libevent
set(EVENT__FORCE_KQUEUE_CHECK ON CACHE BOOL "Force kqueue check of libevent" FORCE)
set(EVENT__DISABLE_SAMPLES ON CACHE BOOL "Disable libevent samples" FORCE)
set(EVENT__DISABLE_TESTS ON CACHE BOOL "Disable libevent tests" FORCE)
set(EVENT__DISABLE_BENCHMARK ON CACHE BOOL "Disable libevent benchmarks" FORCE)
set(EVENT__DISABLE_REGRESS ON CACHE BOOL "Disable libevent regress tests" FORCE)
set(EVENT__LIBRARY_TYPE STATIC CACHE STRING "Build libevent static library" FORCE)
set(EVENT__DISABLE_OPENSSL ON CACHE BOOL "Disable libevent OpenSSL support" FORCE)
set(EVENT__DISABLE_MBEDTLS ON CACHE BOOL "Disable libevent mbedTLS support" FORCE)
set(EVENT__HAVE_PIPE2 OFF CACHE BOOL "Disable pipe2() of libevent" FORCE)

# pjproject
set(PJ_SKIP_EXPERIMENTAL_NOTICE ON CACHE BOOL "Disable pjproject experimental notice" FORCE)

# pjproject/pjlib
set(PJLIB_WITH_LIBUUID OFF CACHE BOOL "Disable libuuid of pjlib" FORCE)
set(PJLIB_WITH_SSL "" CACHE STRING "Disable pjlib SSL" FORCE)

# pjproject/pjnath
set(PJNATH_WITH_UPNP OFF CACHE BOOL "Disable UPnP support of pjnath" FORCE)

# pjproject/pjmedia/general
set(PJMEDIA_WITH_RESAMPLE none CACHE STRING "Disable resampling of pjmedia" FORCE)
set(PJMEDIA_WITH_SPEEX_AEC OFF CACHE BOOL "Disable Speex AEC of pjmedia" FORCE)
set(PJMEDIA_WITH_SRTP OFF CACHE BOOL "Disable SRTP of pjmedia" FORCE)
set(PJMEDIA_WITH_WEBRTC_AEC OFF CACHE BOOL "Disable WebRTC AEC of pjmedia" FORCE)
set(PJMEDIA_WITH_WEBRTC_AEC3 OFF CACHE BOOL "Disable WebRTC AEC3 of pjmedia" FORCE)

# pjproject/pjmedia/video
set(PJMEDIA_WITH_FFMPEG OFF CACHE BOOL "Disable FFmpeg of pjmedia" FORCE)
set(PJMEDIA_WITH_FFMPEG_AVCODEC OFF CACHE BOOL "Disable FFmpeg avcodec of pjmedia" FORCE)
set(PJMEDIA_WITH_FFMPEG_AVDEVICE OFF CACHE BOOL "Disable FFmpeg avdevice of pjmedia" FORCE)
set(PJMEDIA_WITH_FFMPEG_AVFORMAT OFF CACHE BOOL "Disable FFmpeg avformat of pjmedia" FORCE)
set(PJMEDIA_WITH_FFMPEG_AVUTIL OFF CACHE BOOL "Disable FFmpeg avutil of pjmedia" FORCE)
set(PJMEDIA_WITH_FFMPEG_SWSCALE OFF CACHE BOOL "Disable FFmpeg swscale of pjmedia" FORCE)
set(PJMEDIA_WITH_LIBYUV OFF CACHE BOOL "Disable libyuv of pjmedia" FORCE)
set(PJMEDIA_WITH_OPEN_H264_CODEC OFF CACHE BOOL "Disable OpenH264 codec of pjmedia" FORCE)
set(PJMEDIA_WITH_VIDEO OFF CACHE BOOL "Disable video of pjmedia" FORCE)
set(PJMEDIA_WITH_VPX_CODEC OFF CACHE BOOL "Disable VPX codec of pjmedia" FORCE)

# pjproject/pjmedia/codecs
set(PJMEDIA_WITH_ANDROID_MEDIACODEC_CODEC OFF
    CACHE BOOL "Disable Android MediaCodec codec of pjmedia" FORCE)
set(PJMEDIA_WITH_BCG729_CODEC OFF CACHE BOOL "Disable BCG729 codec of pjmedia" FORCE)
set(PJMEDIA_WITH_G711_CODEC OFF CACHE BOOL "Disable G.711 codec of pjmedia" FORCE)
set(PJMEDIA_WITH_G722_CODEC OFF CACHE BOOL "Disable G.722 codec of pjmedia" FORCE)
set(PJMEDIA_WITH_G7221_CODEC OFF CACHE BOOL "Disable G.722.1 codec of pjmedia" FORCE)
set(PJMEDIA_WITH_GSM_CODEC OFF CACHE BOOL "Disable GSM codec of pjmedia" FORCE)
set(PJMEDIA_WITH_ILBC_CODEC OFF CACHE BOOL "Disable iLBC codec of pjmedia" FORCE)
set(PJMEDIA_WITH_L16_CODEC OFF CACHE BOOL "Disable L16 codec of pjmedia" FORCE)
set(PJMEDIA_WITH_LYRA_CODEC OFF CACHE BOOL "Disable Lyra codec of pjmedia" FORCE)
set(PJMEDIA_WITH_OPENCORE_AMRNB_CODEC OFF
    CACHE BOOL "Disable OpenCore AMR-NB codec of pjmedia" FORCE)
set(PJMEDIA_WITH_OPENCORE_AMRWB_CODEC OFF
    CACHE BOOL "Disable OpenCore AMR-WB codec of pjmedia" FORCE)
set(PJMEDIA_WITH_OPUS_CODEC OFF CACHE BOOL "Disable OPUS codec of pjmedia" FORCE)
set(PJMEDIA_WITH_SILK_CODEC OFF CACHE BOOL "Disable SILK codec of pjmedia" FORCE)
set(PJMEDIA_WITH_SPEEX_CODEC OFF CACHE BOOL "Disable Speex codec of pjmedia" FORCE)

# pjproject/pjmedia/audio device
set(PJMEDIA_WITH_AUDIODEV OFF CACHE BOOL "Disable audio device of pjmedia" FORCE)
set(PJMEDIA_WITH_AUDIODEV_ALSA OFF CACHE BOOL "Disable ALSA audio device of pjmedia" FORCE)
set(PJMEDIA_WITH_AUDIODEV_COREAUDIO OFF CACHE BOOL "Disable CoreAudio of pjmedia" FORCE)
set(PJMEDIA_WITH_AUDIODEV_JNI OFF CACHE BOOL "Disable JNI audio device of pjmedia" FORCE)
set(PJMEDIA_WITH_AUDIODEV_NULL OFF CACHE BOOL "Disable null audio device of pjmedia" FORCE)
set(PJMEDIA_WITH_AUDIODEV_OBOE OFF CACHE BOOL "Disable Oboe audio device of pjmedia" FORCE)
set(PJMEDIA_WITH_AUDIODEV_WASAPI OFF CACHE BOOL "Disable WASAPI audio device of pjmedia" FORCE)
set(PJMEDIA_WITH_AUDIODEV_WMME OFF CACHE BOOL "Disable WMME audio device of pjmedia" FORCE)

# pjproject/pjmedia/video device
set(PJMEDIA_WITH_VIDEODEV OFF CACHE BOOL "Disable video device of pjmedia" FORCE)
set(PJMEDIA_WITH_VIDEODEV_AVI OFF CACHE BOOL "Disable AVI video device of pjmedia" FORCE)
set(PJMEDIA_WITH_VIDEODEV_DSHOW OFF CACHE BOOL "Disable DirectShow video device of pjmedia" FORCE)
set(PJMEDIA_WITH_VIDEODEV_FFMPEG OFF CACHE BOOL "Disable FFmpeg video device of pjmedia" FORCE)
set(PJMEDIA_WITH_VIDEODEV_METAL OFF CACHE BOOL "Disable Metal video device of pjmedia" FORCE)
set(PJMEDIA_WITH_VIDEODEV_OPENGL OFF CACHE BOOL "Disable OpenGL video device of pjmedia" FORCE)
set(PJMEDIA_WITH_VIDEODEV_QT OFF CACHE BOOL "Disable Qt video device of pjmedia" FORCE)
set(PJMEDIA_WITH_VIDEODEV_SDL OFF CACHE BOOL "Disable SDL video device of pjmedia" FORCE)
set(PJMEDIA_WITH_VIDEODEV_V4L2 OFF CACHE BOOL "Disable V4L2 video device of pjmedia" FORCE)

# pjproject/pjsip
set(PJSIP_WITH_TLS OFF CACHE BOOL "Disable TLS transport of pjsip" FORCE)
set(SRTP_WITH_OPENSSL OFF CACHE BOOL "Disable OpenSSL support of bundled srtp of pjsip" FORCE)

# rapidyaml
set(RYML_INSTALL OFF CACHE BOOL "Disable rapidyaml install" FORCE)
set(RYML_USE_ASSERT OFF CACHE BOOL "Disable rapidyaml assertions" FORCE)
