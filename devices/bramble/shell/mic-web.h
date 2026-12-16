static gint64 last_app_touch;
static gboolean permission(WebKitWebView *web, WebKitPermissionRequest *request, void *unused) {
    (void)unused;
    const char *uri = webkit_web_view_get_uri(web);
    if (WEBKIT_IS_USER_MEDIA_PERMISSION_REQUEST(request) && uri && g_str_has_prefix(uri, APP_URL)) {
        WebKitUserMediaPermissionRequest *media = WEBKIT_USER_MEDIA_PERMISSION_REQUEST(request);
        if (webkit_user_media_permission_is_for_audio_device(media) &&
            !webkit_user_media_permission_is_for_video_device(media) &&
            !webkit_user_media_permission_is_for_display_device(media) &&
            last_app_touch && g_get_monotonic_time()-last_app_touch < 10000000) {
            webkit_permission_request_allow(request);
            return TRUE;
        }
    }
    webkit_permission_request_deny(request);
    return TRUE;
}

static void capture_state(WebKitWebView *web, GParamSpec *spec, void *unused) {
    (void)spec; (void)unused;
    int active = webkit_web_view_get_microphone_capture_state(web) == WEBKIT_MEDIA_CAPTURE_STATE_ACTIVE;
    transmit(CHANNEL, (struct event){.op=APP_MIC, .a=active});
    fprintf(stderr, "Microphone state %d\n", active);
}
