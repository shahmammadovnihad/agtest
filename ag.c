#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <curl/curl.h>

#define HOST      "speed.cloudflare.com"
#define PINGS      20
#define DOWN_BYTES "10000000"
#define UP_BYTES 5000000

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static void local_ip(const struct addrinfo *target, char *ip, size_t size) {
    struct sockaddr_in local;
    socklen_t len = sizeof local;
    snprintf(ip, size, "unknown");

    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return;
    if (connect(s, target->ai_addr, target->ai_addrlen) == 0 &&
        getsockname(s, (struct sockaddr *)&local, &len) == 0)
        inet_ntop(AF_INET, &local.sin_addr, ip, size);
    close(s);
}

static double tcp_ping(const struct addrinfo *target) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;

    struct timeval timeout = {3, 0};
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);

    double start = now_ms();
    int r = connect(s, target->ai_addr, target->ai_addrlen);
    double end = now_ms();
    close(s);
    return r == 0 ? end - start : -1;
}

static size_t discard(char *data, size_t size, size_t count, void *u) {
    (void)data; (void)u;
    return size * count;
}

static double measure_speed(int upload) {
    CURL *c = curl_easy_init();
    if (!c) return -1;

    struct curl_slist *headers = NULL;
    char *data = NULL;

    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, discard);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "agtest/1.0");

    if (upload) {
        data = calloc(UP_BYTES, 1);
        if (!data) { curl_easy_cleanup(c); return -1; }
        headers = curl_slist_append(headers, "Content-Type: application/octet-stream");
        headers = curl_slist_append(headers, "Expect:");
        curl_easy_setopt(c, CURLOPT_URL, "https://" HOST "/__up");
        curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(c, CURLOPT_POSTFIELDS, data);
        curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long)UP_BYTES);
    } else {
        curl_easy_setopt(c, CURLOPT_URL,
                         "https://" HOST "/__down?bytes=" DOWN_BYTES);
    }

    CURLcode r = curl_easy_perform(c);
    long status = 0;
    curl_off_t speed = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_getinfo(c, upload ? CURLINFO_SPEED_UPLOAD_T
                                 : CURLINFO_SPEED_DOWNLOAD_T, &speed);

    if (r != CURLE_OK)
        printf("   Error: %s\n", curl_easy_strerror(r));
    else if (status != 200)
        printf("   Server error: %ld\n", status);

    curl_slist_free_all(headers);
    curl_easy_cleanup(c);
    free(data);

    if (r != CURLE_OK || status != 200) return -1;
    return speed * 8.0 / 1e6;
}

#define C_TITLE "\033[1;36m"
#define C_GOOD    "\033[1;32m"
#define C_FAIR   "\033[1;33m"
#define C_BAD   "\033[1;31m"
#define C_RESET     "\033[0m"

static void section(const char *text) {
    printf("\n" C_TITLE "== %s ==" C_RESET "\n", text);
}

static void print_speed(const char *name, double mbps) {
    if (mbps < 0) {
        printf(" %-8s " C_BAD "failed" C_RESET "\n", name);
        return;
    }
    int filled = (int)(mbps / 5.0);
    if (filled > 20) filled = 20;
    printf(" %-8s " C_GOOD, name);
    for (int i = 0; i < 20; i++) putchar(i < filled ? '#' : '.');
    printf(C_RESET " %.1f Mbps\n", mbps);
}

int main(void) {
    struct addrinfo hints = {0}, *target;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    if (getaddrinfo(HOST, "443", &hints, &target) != 0) {
        printf("Could not resolve host. Check your connection.\n");
        return 1;
    }

    char ip[INET_ADDRSTRLEN];
    local_ip(target, ip, sizeof ip);

    printf("\033[2J\033[H" C_TITLE
           "+------------------------------+\n"
           "|        NETWORK TEST          |\n"
           "+------------------------------+\n" C_RESET);
    printf(" Server: %s\n\n Testing latency ", HOST);

    int ok = 0;
    double total = 0, min_ms = 0, max_ms = 0, prev = -1;
    double diff_sum = 0;
    int diffs = 0;

    for (int i = 0; i < PINGS; i++) {
        double ms = tcp_ping(target);
        if (ms >= 0) {
            if (ok == 0 || ms < min_ms) min_ms = ms;
            if (ms > max_ms) max_ms = ms;
            total += ms;
            ok++;
            if (prev >= 0) {
                double diff = ms - prev;
                diff_sum += diff < 0 ? -diff : diff;
                diffs++;
            }
        }
        prev = ms;
        putchar(ms >= 0 ? '.' : 'x');
        fflush(stdout);
        usleep(200000);
    }
    freeaddrinfo(target);

    curl_global_init(CURL_GLOBAL_DEFAULT);
    printf("\n Testing download...\n");
    double download = measure_speed(0);
    printf(" Testing upload...\n");
    double upload = measure_speed(1);
    curl_global_cleanup();

    double failed = (PINGS - ok) * 100.0 / PINGS;

    section("CONNECTION");
    printf(" Local IP   %s\n", ip);

    section("LATENCY");
    if (ok > 0) {
        printf(" Average    %.1f ms\n", total / ok);
        printf(" Min/Max    %.1f / %.1f ms\n", min_ms, max_ms);
        if (diffs > 0)
            printf(" Jitter     %.1f ms\n", diff_sum / diffs);
    } else {
        printf(" " C_BAD "failed" C_RESET "\n");
    }
    printf(" Failed     %%%.0f\n", failed);

    section("SPEED");
    print_speed("Download", download);
    print_speed("Upload", upload);

    section("SUMMARY");
    if (ok == 0)
        printf(" " C_BAD "No connection" C_RESET "\n");
    else if (failed > 5 || total / ok > 150)
        printf(" " C_BAD "Poor" C_RESET " (based on latency and failures)\n");
    else if (failed == 0 && total / ok < 50)
        printf(" " C_GOOD "Good" C_RESET " (based on latency and failures)\n");
    else
        printf(" " C_FAIR "Fair" C_RESET " (based on latency and failures)\n");
    return 0;
}
