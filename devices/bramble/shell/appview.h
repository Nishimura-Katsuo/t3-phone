// The app has no device handler. The native side accepts only focus state
// and a request to pair with the fixed loopback origin.
static void app_message(WebKitUserContentManager *manager, JSCValue *value, void *unused) {
    (void)manager; (void)unused;
    if (!jsc_value_is_string(value)) return;
    char *s = jsc_value_to_string(value);
    if (!strcmp(s, "mic-off")) {
        transmit(CHANNEL, (struct event){.op=APP_MIC});
    } else if (!strcmp(s, "mic-on")) {
        if (webkit_web_view_get_microphone_capture_state(view) == WEBKIT_MEDIA_CAPTURE_STATE_ACTIVE)
            transmit(CHANNEL, (struct event){.op=APP_MIC, .a=1});
    } else if (!strcmp(s, "pair")) {
        if (send(5, "P", 1, MSG_NOSIGNAL|MSG_DONTWAIT) < 0)
            fprintf(stderr, "Pairing service unavailable\n");
    } else if (!strcmp(s, "show") || !strcmp(s, "hide")) {
        wpe_view_backend_dispatch_set_size(backend, WIDTH/SCALE,
            APP_HEIGHT - (!strcmp(s, "show") ? KEY_HEIGHT : 0));
    }
    g_free(s);
}

static gboolean paired(gint fd, GIOCondition reason, gpointer unused) {
    (void)unused;
    char token[2048];
    if (reason & (G_IO_ERR|G_IO_HUP)) return G_SOURCE_REMOVE;
    ssize_t n = recv(fd, token, sizeof token-1, 0);
    if (n <= 0) return G_SOURCE_REMOVE;
    if (n > 1) {
        token[n] = 0;
        char *escaped = g_uri_escape_string(token, NULL, FALSE);
        char *url = g_strconcat(APP_URL "pair#token=", escaped, NULL);
        webkit_web_view_load_uri(view, url);
        g_free(url);
        g_free(escaped);
    }
    return G_SOURCE_CONTINUE;
}

static gboolean retry_app(gpointer unused) {
    (void)unused;
    webkit_web_view_load_uri(view, APP_URL);
    return G_SOURCE_REMOVE;
}

static gboolean app_failed(WebKitWebView *web, WebKitLoadEvent event, const char *uri,
                           GError *error, void *unused) {
    (void)event; (void)unused;
    if (!uri || !g_str_has_prefix(uri, APP_URL) ||
        g_error_matches(error, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED)) return FALSE;
    webkit_web_view_load_alternate_html(web,
        "<meta name=viewport content='width=device-width'><body style='display:grid;"
        "place-items:center;background:#10131a;color:white;font:16px sans-serif'>"
        "Reconnecting to T3 Code…</body>", APP_URL, NULL);
    g_timeout_add_seconds(5, retry_app, NULL);
    return TRUE;
}

static void setup_app(WebKitUserContentManager *manager) {
    // Set an initial preference in this profile only. Respect later user changes.
    WebKitColor background = {0, 0, 0, 1};
    webkit_web_view_set_background_color(view, &background);
    WebKitUserScript *theme = webkit_user_script_new(
        "if (!localStorage.getItem('pixel:appearance-initialized')) {"
        "localStorage.setItem('t3code:theme-appearance-mode','dark');"
        "localStorage.setItem('t3code:theme-follow-system','false');"
        "localStorage.setItem('pixel:appearance-initialized','1');}",
        WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, NULL, NULL);
    webkit_user_content_manager_add_script(manager, theme);
    webkit_user_script_unref(theme);
    WebKitNetworkSession *session = webkit_web_view_get_network_session(view);
    webkit_cookie_manager_set_persistent_storage(webkit_network_session_get_cookie_manager(session),
        "/var/lib/t3view/cookies.sqlite", WEBKIT_COOKIE_PERSISTENT_STORAGE_SQLITE);
    g_unix_fd_add(5, G_IO_IN|G_IO_ERR|G_IO_HUP, paired, NULL);
    g_signal_connect(manager, "script-message-received::app", G_CALLBACK(app_message), NULL);
    webkit_user_content_manager_register_script_message_handler(manager, "app", NULL);
    char *source = NULL;
    if (g_file_get_contents("/opt/t3-phone/shell/t3-input.js", &source, NULL, NULL)) {
        WebKitUserScript *script = webkit_user_script_new(source,
            WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, NULL, NULL);
        webkit_user_content_manager_add_script(manager, script);
        webkit_user_script_unref(script);
        g_free(source);
    }
}
