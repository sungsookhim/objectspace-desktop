/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * Sound and video (0.9 step 10): Objectspace's preview plug-in for sounds
 * and videos, through GStreamer (sdk/osd_preview.h). A video: its first
 * picture at open, its pictures while it plays, scaled to the room given;
 * a sound: no pictures (the shell shows the file's own), only where it is.
 * Sound goes to the sound server (through PulseAudio's protocol, else PipeWire's);
 * none reachable: played silent. OSD_PREVIEW_AUDIO=none: always silent (tests).
 */
#define _GNU_SOURCE
#include <gst/app/gstappsink.h>
#include <gst/gst.h>
#include <gst/pbutils/pbutils.h>
#include <gst/video/video.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "osd_preview.h"

struct pv {
    osd_preview_host *host;
    GstElement *pipe;
    pthread_t thread;
    volatile bool stop;
    volatile bool playing;
    bool video;
    int64_t len;   /* ms, -1: not known */
};

static void report(struct pv *p)
{
    gint64 pos = 0, len = -1;
    if (!gst_element_query_position(p->pipe, GST_FORMAT_TIME, &pos)) pos = 0;
    if (gst_element_query_duration(p->pipe, GST_FORMAT_TIME, &len) && len > 0) p->len = len / GST_MSECOND;
    osd_preview_state(p->host, p->playing, pos / GST_MSECOND, p->len);
}

static GstFlowReturn send_sample(struct pv *p, GstSample *s)
{
    if (!s) return GST_FLOW_OK;
    GstVideoInfo vi;
    GstBuffer *b = gst_sample_get_buffer(s);
    GstMapInfo m;
    if (gst_video_info_from_caps(&vi, gst_sample_get_caps(s)) && b && gst_buffer_map(b, &m, GST_MAP_READ)) {
        osd_preview_frame(p->host, GST_VIDEO_INFO_WIDTH(&vi), GST_VIDEO_INFO_HEIGHT(&vi), GST_VIDEO_INFO_PLANE_STRIDE(&vi, 0), m.data);
        gst_buffer_unmap(b, &m);
    }
    gst_sample_unref(s);
    return GST_FLOW_OK;
}

static GstFlowReturn on_preroll(GstAppSink *sink, gpointer data) { return send_sample(data, gst_app_sink_pull_preroll(sink)); }
static GstFlowReturn on_sample(GstAppSink *sink, gpointer data) { return send_sample(data, gst_app_sink_pull_sample(sink)); }

/* the bus, and where it is every 0.2 s while playing */
static void *watch(void *arg)
{
    struct pv *p = arg;
    GstBus *bus = gst_element_get_bus(p->pipe);
    while (!p->stop) {
        GstMessage *m = gst_bus_timed_pop(bus, 200 * GST_MSECOND);
        if (m) {
            switch (GST_MESSAGE_TYPE(m)) {
            case GST_MESSAGE_EOS:   /* at its end: back to the start, stopped */
                p->playing = false;
                gst_element_set_state(p->pipe, GST_STATE_PAUSED);
                gst_element_seek_simple(p->pipe, GST_FORMAT_TIME, GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT, 0);
                osd_preview_state(p->host, 0, 0, p->len);
                break;
            case GST_MESSAGE_ERROR: {
                GError *e = NULL;
                gst_message_parse_error(m, &e, NULL);
                osd_preview_failed(p->host, e ? e->message : "it cannot be played");
                if (e) g_error_free(e);
                p->playing = false;
                p->stop = true;
                break;
            }
            case GST_MESSAGE_ASYNC_DONE:   /* ready, or a seek done */
                report(p);
                break;
            default:
                break;
            }
            gst_message_unref(m);
        } else if (p->playing) report(p);
    }
    gst_object_unref(bus);
    return NULL;
}

static void fit(int w, int h, int maxw, int maxh, int *ow, int *oh)
{
    double s = 1;
    if (w > maxw) s = (double)maxw / w;
    if (h * s > maxh) s = (double)maxh / h;
    *ow = (int)(w * s + 0.5) & ~1;   /* (even: some converters want it) */
    *oh = (int)(h * s + 0.5) & ~1;
    if (*ow < 2) *ow = 2;
    if (*oh < 2) *oh = 2;
}

static void *pv_open(osd_preview_host *host, const char *path, int maxw, int maxh)
{
    /* GStreamer's list of its plug-ins kept in the data folder (the only
     * place the sandbox lets it write) */
    const char *data = getenv("OSD_PREVIEW_DATA");
    if (data && *data) {
        char reg[4096];
        snprintf(reg, sizeof reg, "%s/gst-registry.bin", data);
        setenv("GST_REGISTRY", reg, 1);
        setenv("XDG_CACHE_HOME", data, 1);
        /* a cookie of its own (the user's is outside the sandbox): the
         * sound server knows the user by the socket's credentials */
        char ck[4096];
        snprintf(ck, sizeof ck, "%s/pulse-cookie", data);
        FILE *f = fopen(ck, "r");
        if (!f && (f = fopen(ck, "w"))) for (int i = 0; i < 256; i++) fputc(0, f);
        if (f) fclose(f);
        setenv("PULSE_COOKIE", ck, 0);
    }
    /* (libpulse's warnings: its cookie, outside the sandbox, not needed by PipeWire) */
    setenv("PULSE_LOG", "0", 0);
    GError *err = NULL;
    if (!gst_init_check(NULL, NULL, &err)) {
        osd_preview_failed(host, err ? err->message : "GStreamer did not start");
        return NULL;
    }
    gchar *uri = gst_filename_to_uri(path, NULL);
    /* what it is: its streams, size and length */
    GstDiscoverer *d = gst_discoverer_new(8 * GST_SECOND, &err);
    GstDiscovererInfo *info = d && uri ? gst_discoverer_discover_uri(d, uri, &err) : NULL;
    if (!info || gst_discoverer_info_get_result(info) != GST_DISCOVERER_OK) {
        osd_preview_failed(host, err && err->message ? err->message : "not a sound or a video GStreamer can read");
        if (info) g_object_unref(info);
        if (d) g_object_unref(d);
        g_free(uri);
        return NULL;
    }
    int vw = 0, vh = 0;
    GList *vs = gst_discoverer_info_get_video_streams(info), *as = gst_discoverer_info_get_audio_streams(info);
    for (GList *l = vs; l; l = l->next) {
        GstDiscovererVideoInfo *v = l->data;
        if (gst_discoverer_video_info_is_image(v)) continue;   /* (a sound's cover) */
        vw = (int)gst_discoverer_video_info_get_width(v);
        vh = (int)gst_discoverer_video_info_get_height(v);
        guint pn = gst_discoverer_video_info_get_par_num(v), pd = gst_discoverer_video_info_get_par_denom(v);
        if (pn && pd && pn != pd) vw = (int)((double)vw * pn / pd + 0.5);
        break;
    }
    bool audio = as != NULL;
    gst_discoverer_stream_info_list_free(vs);
    gst_discoverer_stream_info_list_free(as);
    GstClockTime dur = gst_discoverer_info_get_duration(info);
    g_object_unref(info);
    g_object_unref(d);
    if (vw <= 0 && !audio) {
        osd_preview_failed(host, "not a sound or a video");
        g_free(uri);
        return NULL;
    }
    struct pv *p = calloc(1, sizeof *p);
    p->host = host;
    p->video = vw > 0 && vh > 0;
    p->len = GST_CLOCK_TIME_IS_VALID(dur) ? (int64_t)(dur / GST_MSECOND) : -1;
    char line[128];
    int secs = p->len >= 0 ? (int)((p->len + 500) / 1000) : -1;
    char t[32] = "";
    if (secs >= 3600) snprintf(t, sizeof t, "%d:%02d:%02d", secs / 3600, secs / 60 % 60, secs % 60);
    else if (secs >= 0) snprintf(t, sizeof t, "%d:%02d", secs / 60, secs % 60);
    if (p->video) snprintf(line, sizeof line, "%s%s%d x %d", t, *t ? ", " : "", vw, vh);
    else snprintf(line, sizeof line, "%s", t);
    if (*line) osd_preview_info(host, "length", line);

    p->pipe = gst_element_factory_make("playbin", NULL);
    if (!p->pipe) {
        osd_preview_failed(host, "GStreamer's playbin is missing (gstreamer1-plugins-base)");
        free(p);
        g_free(uri);
        return NULL;
    }
    g_object_set(p->pipe, "uri", uri, NULL);
    g_free(uri);
    if (p->video) {
        int ow, oh;
        fit(vw, vh, maxw, maxh, &ow, &oh);
        GstElement *bin = gst_parse_bin_from_description("videoconvert ! videoscale ! capsfilter name=cf ! appsink name=out", TRUE, NULL);
        GstElement *cf = bin ? gst_bin_get_by_name(GST_BIN(bin), "cf") : NULL, *out = bin ? gst_bin_get_by_name(GST_BIN(bin), "out") : NULL;
        if (!cf || !out) {
            osd_preview_failed(host, "GStreamer's videoconvert or videoscale is missing (gstreamer1-plugins-base)");
            gst_object_unref(p->pipe);
            free(p);
            return NULL;
        }
        GstCaps *caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "BGRx", "width", G_TYPE_INT, ow, "height", G_TYPE_INT, oh,
                                            "pixel-aspect-ratio", GST_TYPE_FRACTION, 1, 1, NULL);
        g_object_set(cf, "caps", caps, NULL);
        gst_caps_unref(caps);
        GstAppSinkCallbacks cb = { .new_preroll = on_preroll, .new_sample = on_sample };
        gst_app_sink_set_callbacks(GST_APP_SINK(out), &cb, p, NULL);
        g_object_set(out, "max-buffers", 2, "drop", TRUE, NULL);
        g_object_set(p->pipe, "video-sink", bin, NULL);
        gst_object_unref(cf);
        gst_object_unref(out);
    } else {
        g_object_set(p->pipe, "flags", 0x2 /* audio only */, NULL);
    }
    /* the sound server: reachable, else silent */
    const char *am = getenv("OSD_PREVIEW_AUDIO");
    GstElement *as_ = NULL;
    if (!am || strcmp(am, "none")) {
        /* PulseAudio's protocol first (PipeWire's pipewire-pulse; its folder
         * readable in the sandbox): GStreamer's pipewiresink stops after a
         * pause (1.28, "failed to dequeue buffer"); then PipeWire's own */
        static const char *const sinks[] = { "pulsesink", "pipewiresink", NULL };
        for (int i = 0; sinks[i] && !as_; i++) {   /* (tried with one thrown away; the pipeline gets a new one) */
            GstElement *t = gst_element_factory_make(sinks[i], NULL);
            if (!t) continue;
            bool ok = gst_element_set_state(t, GST_STATE_READY) != GST_STATE_CHANGE_FAILURE;
            gst_element_set_state(t, GST_STATE_NULL);
            gst_object_unref(t);
            if (ok) as_ = gst_element_factory_make(sinks[i], NULL);
        }
    }
    if (!as_) {
        as_ = gst_element_factory_make("fakesink", NULL);
        if (as_) g_object_set(as_, "sync", TRUE, NULL);
        if (audio) osd_preview_info(host, "sound", "none (no sound server)");
    }
    if (as_) g_object_set(p->pipe, "audio-sink", as_, NULL);
    if (gst_element_set_state(p->pipe, GST_STATE_PAUSED) == GST_STATE_CHANGE_FAILURE) {
        osd_preview_failed(host, "it cannot be played");
        gst_object_unref(p->pipe);
        free(p);
        return NULL;
    }
    pthread_create(&p->thread, NULL, watch, p);
    return p;
}

static void pv_play(void *self)
{
    struct pv *p = self;
    p->playing = true;
    gst_element_set_state(p->pipe, GST_STATE_PLAYING);
    report(p);
}

static void pv_pause(void *self)
{
    struct pv *p = self;
    p->playing = false;
    gst_element_set_state(p->pipe, GST_STATE_PAUSED);
    report(p);
}

static void pv_seek(void *self, int64_t ms)
{
    struct pv *p = self;
    if (ms < 0) ms = 0;
    if (p->len > 0 && ms > p->len) ms = p->len;
    gst_element_seek_simple(p->pipe, GST_FORMAT_TIME, GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT, ms * GST_MSECOND);
    osd_preview_state(p->host, p->playing, ms, p->len);
}

static void pv_close(void *self)
{
    struct pv *p = self;
    p->stop = true;
    pthread_join(p->thread, NULL);
    gst_element_set_state(p->pipe, GST_STATE_NULL);
    gst_object_unref(p->pipe);
    free(p);
}

const osd_preview_plugin osd_preview_v1 = {
    .abi = OSD_PREVIEW_ABI,
    .open = pv_open,
    .play = pv_play,
    .pause = pv_pause,
    .seek = pv_seek,
    .close = pv_close,
};
