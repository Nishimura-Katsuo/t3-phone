// Hold the codec's ADC switch only during a foreground capture. EOF also
// releases the switch if the display process exits unexpectedly.
static int mic_pipe = -1;
static pid_t mic_worker;
static uint32_t app_touched;

static void stop_mic(void) {
    if (mic_pipe < 0) return;
    close(mic_pipe);
    mic_pipe = -1;
    transmit(peer, (struct event){.op=APP_MIC});
}

static void set_mic(int on) {
    if (!on) { stop_mic(); return; }
    if (mic_worker && mic_pipe < 0 && waitpid(mic_worker, NULL, WNOHANG) == mic_worker) mic_worker = 0;
    if (mic_pipe >= 0 || mic_worker || asleep || page != APP_PAGE ||
        !app_touched || millis()-app_touched > 12000) return;
    int pair[2];
    if (pipe2(pair, O_CLOEXEC)) return;
    pid_t pid = fork();
    if (!pid) {
        if (dup2(pair[0], STDIN_FILENO) < 0) _exit(1);
        close_range(3, ~0U, 0);
        signal(SIGTERM, SIG_DFL);
        execl("/bin/bash", "bash", "/opt/t3-phone/audio/mic-switch", NULL);
        _exit(1);
    }
    close(pair[0]);
    if (pid < 0) { close(pair[1]); return; }
    mic_worker = pid;
    mic_pipe = pair[1];
    transmit(peer, (struct event){.op=APP_MIC, .a=1});
}

static void mic_poll(void) {
    if (mic_worker && waitpid(mic_worker, NULL, WNOHANG) == mic_worker) {
        mic_worker = 0;
        stop_mic();
    }
}
