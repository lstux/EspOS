/* ping: ICMP echo, nmap: the hosts of the local network (ARP) and their open TCP ports */
#include "eos_commands.h"
#include "eos_shell.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netdb.h>
#include <arpa/inet.h>
#include "esp_netif.h"
#include "esp_timer.h"
#include "lwip/etharp.h"
#include "lwip/netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define ICMP_ECHO_REPLY 0
#define ICMP_ECHO_REQUEST 8
#define PING_PAYLOAD 56

static int64_t now_us(void) { return esp_timer_get_time(); }

/* Sleeps in slices of 50 ms. False when the user asked to stop. */
static bool wait_ms(int ms)
{
    while (ms > 0) {
        if (eos_shell_wants_stop()) return false;
        const int slice = ms < 50 ? ms : 50;
        vTaskDelay(pdMS_TO_TICKS(slice) ? pdMS_TO_TICKS(slice) : 1);
        ms -= slice;
    }
    return true;
}

/* ---- ping ---- */

static uint16_t checksum(const uint8_t *data, size_t size)
{
    uint32_t sum = 0;
    for (; size > 1; size -= 2, data += 2) sum += (data[0] << 8) | data[1];
    if (size) sum += data[0] << 8;
    while (sum >> 16) sum = (sum & 0xffff) + (sum >> 16);
    return (uint16_t)~sum;
}

static bool resolve(const char *host, struct in_addr *out)
{
    if (inet_aton(host, out)) return true;
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *result = NULL;
    if (getaddrinfo(host, NULL, &hints, &result) != 0 || !result) return false;
    *out = ((struct sockaddr_in *)result->ai_addr)->sin_addr;
    freeaddrinfo(result);
    return true;
}

int cmd_ping(int argc, char **argv)
{
    int count = 4, timeout_ms = 1000;
    const char *host = NULL;
    bool valid = true;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) count = atoi(argv[++i]);
        else if (strcmp(argv[i], "-W") == 0 && i + 1 < argc) timeout_ms = atoi(argv[++i]);
        else if (argv[i][0] != '-' && !host) host = argv[i];
        else valid = false;
    }
    if (!valid || !host || count < 0 || timeout_ms < 1) {
        printf("usage: ping [-c count] [-W timeout ms] <host>   Ctrl+C or Esc to stop\n"
               "       count 0 pings until stopped (4 by default)\n");
        return 2;
    }
    struct sockaddr_in target = { .sin_family = AF_INET };
    if (!resolve(host, &target.sin_addr)) {
        printf("ping: unknown host %s\n", host);
        return 1;
    }
    int sock = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
    if (sock < 0) {
        printf("ping: no raw socket (%s)\n", strerror(errno));
        return 1;
    }
    fcntl(sock, F_SETFL, fcntl(sock, F_GETFL, 0) | O_NONBLOCK);
    char address[16];
    inet_ntop(AF_INET, &target.sin_addr, address, sizeof(address));
    printf("PING %s (%s): %d data bytes\n", host, address, PING_PAYLOAD);

    const uint16_t id = (uint16_t)(esp_timer_get_time() & 0xffff);
    uint8_t packet[8 + PING_PAYLOAD], reply[128];
    int sent = 0, received = 0;
    int64_t min = INT64_MAX, max = 0, total = 0;
    for (int seq = 1; count == 0 || seq <= count; seq++) {
        memset(packet, 0, sizeof(packet));
        packet[0] = ICMP_ECHO_REQUEST;
        packet[4] = id >> 8; packet[5] = id & 0xff;
        packet[6] = seq >> 8; packet[7] = seq & 0xff;
        for (int i = 8; i < (int)sizeof(packet); i++) packet[i] = (uint8_t)i;
        const uint16_t sum = checksum(packet, sizeof(packet));
        packet[2] = sum >> 8; packet[3] = sum & 0xff;

        const int64_t start = now_us();
        sent++;
        bool answered = false, stop = false;
        if (sendto(sock, packet, sizeof(packet), 0, (struct sockaddr *)&target, sizeof(target)) < 0) {
            /* No route, or the host doesn't answer the ARP request: a lost packet, as with ping on a computer */
            printf("ping: sendto: %s\n", strerror(errno));
            if (!wait_ms(1000)) break;
            continue;
        }
        while (!answered) {
            if (eos_shell_wants_stop()) { stop = true; break; }
            const int64_t left = (int64_t)timeout_ms * 1000 - (now_us() - start);
            if (left <= 0) break;
            const int64_t slice = left < 100000 ? left : 100000;
            struct timeval tv = { .tv_sec = slice / 1000000, .tv_usec = slice % 1000000 };
            fd_set read_set;
            FD_ZERO(&read_set);
            FD_SET(sock, &read_set);
            if (select(sock + 1, &read_set, NULL, NULL, &tv) <= 0) continue;
            struct sockaddr_in from;
            socklen_t from_len = sizeof(from);
            const int n = recvfrom(sock, reply, sizeof(reply), MSG_DONTWAIT, (struct sockaddr *)&from, &from_len);
            if (n < 20 + 8) continue;
            const int header = (reply[0] & 0x0f) * 4;
            if (n < header + 8) continue;
            const uint8_t *icmp = reply + header;
            if (icmp[0] != ICMP_ECHO_REPLY || ((icmp[4] << 8) | icmp[5]) != id || ((icmp[6] << 8) | icmp[7]) != seq) continue;
            const int64_t rtt = now_us() - start;
            char source[16];
            inet_ntop(AF_INET, &from.sin_addr, source, sizeof(source));
            printf("%d bytes from %s: icmp_seq=%d ttl=%d time=%u.%u ms\n", n - header, source, seq, reply[8],
                   (unsigned)(rtt / 1000), (unsigned)(rtt % 1000 / 100));
            received++;
            total += rtt;
            if (rtt < min) min = rtt;
            if (rtt > max) max = rtt;
            answered = true;
        }
        if (stop) break;
        if (!answered) printf("Request timeout for icmp_seq %d\n", seq);
        if ((count == 0 || seq < count) && answered) {
            const int64_t rest = 1000000 - (now_us() - start);
            if (rest > 0 && !wait_ms((int)(rest / 1000))) break;
        }
    }
    close(sock);
    printf("--- %s ping statistics ---\n%d packets transmitted, %d received, %d%% packet loss\n", host, sent, received,
           sent ? (sent - received) * 100 / sent : 0);
    if (received) {
        const int64_t avg = total / received;
        printf("round-trip min/avg/max = %u.%u/%u.%u/%u.%u ms\n", (unsigned)(min / 1000), (unsigned)(min % 1000 / 100),
               (unsigned)(avg / 1000), (unsigned)(avg % 1000 / 100), (unsigned)(max / 1000), (unsigned)(max % 1000 / 100));
    }
    return received ? 0 : 1;
}

/* ---- nmap ---- */

#define MAX_PORTS 16
#define ARP_BATCH 6                 /* the ARP table of lwIP holds 10 entries */

typedef struct {
    char ifname[NETIF_NAMESIZE];
    ip4_addr_t ip;
    struct eth_addr mac;
    bool found;
    bool request;                   /* true: send a request, false: look the address up */
} arp_job_t;

/* Runs in the tcpip task: lwIP's ARP table isn't thread safe */
static esp_err_t arp_run(void *arg)
{
    arp_job_t *job = arg;
    struct netif *netif = netif_find(job->ifname);
    job->found = false;
    if (!netif) return ESP_FAIL;
    if (job->request) {
        etharp_request(netif, &job->ip);
        return ESP_OK;
    }
    struct eth_addr *mac;
    const ip4_addr_t *ip;
    job->found = etharp_find_addr(netif, &job->ip, &mac, &ip) >= 0;
    if (job->found) job->mac = *mac;
    return ESP_OK;
}

static esp_netif_t *station(void)
{
    static const char *const keys[] = { "WIFI_STA_DEF", "ETH_DEF" };
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        esp_netif_t *netif = esp_netif_get_handle_from_ifkey(keys[i]);
        esp_netif_ip_info_t info;
        if (netif && esp_netif_get_ip_info(netif, &info) == ESP_OK && info.ip.addr) return netif;
    }
    return NULL;
}

/* "22,80,443" or "20-25,80". Returns the count, -1 when invalid. */
static int parse_ports(const char *text, uint16_t *ports)
{
    int count = 0;
    while (*text) {
        char *end;
        long first = strtol(text, &end, 10), last = first;
        if (end == text || first < 1 || first > 65535) return -1;
        if (*end == '-') {
            text = end + 1;
            last = strtol(text, &end, 10);
            if (end == text || last < first || last > 65535) return -1;
        }
        for (long p = first; p <= last; p++) {
            if (count == MAX_PORTS) return -1;
            ports[count++] = (uint16_t)p;
        }
        if (*end == ',') end++;
        else if (*end) return -1;
        text = end;
    }
    return count;
}

static bool port_open(struct in_addr address, uint16_t port, int timeout_ms)
{
    int sock = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    if (sock < 0) return false;
    fcntl(sock, F_SETFL, fcntl(sock, F_GETFL, 0) | O_NONBLOCK);
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(port), .sin_addr = address };
    bool open = false;
    if (connect(sock, (struct sockaddr *)&to, sizeof(to)) == 0) open = true;
    else if (errno == EINPROGRESS) {
        fd_set write_set;
        FD_ZERO(&write_set);
        FD_SET(sock, &write_set);
        struct timeval tv = { .tv_sec = timeout_ms / 1000, .tv_usec = timeout_ms % 1000 * 1000 };
        if (select(sock + 1, NULL, &write_set, NULL, &tv) > 0) {
            int error = 1;
            socklen_t size = sizeof(error);
            getsockopt(sock, SOL_SOCKET, SO_ERROR, &error, &size);
            open = error == 0;
        }
    }
    close(sock);
    return open;
}

int cmd_nmap(int argc, char **argv)
{
    uint16_t ports[MAX_PORTS];
    int port_count = 0;
    bool valid = true;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            port_count = parse_ports(argv[++i], ports);
            if (port_count < 0) valid = false;
        } else valid = false;
    }
    if (!valid) {
        printf("usage: nmap [-p ports]   Ctrl+C or Esc to stop\n"
               "       lists the hosts of the local network; -p 22,80,443 or -p 20-25 (at most %d) also tests those TCP ports\n", MAX_PORTS);
        return 2;
    }
    esp_netif_t *handle = station();
    if (!handle) {
        printf("nmap: not connected to a network\n");
        return 1;
    }
    esp_netif_ip_info_t info;
    esp_netif_get_ip_info(handle, &info);
    arp_job_t job = { 0 };
    if (esp_netif_get_netif_impl_name(handle, job.ifname) != ESP_OK) {
        printf("nmap: no network interface\n");
        return 1;
    }
    /* Only the /24 around our address at most: 254 hosts take a few seconds */
    uint32_t mask = lwip_ntohl(info.netmask.addr);
    if (mask < 0xffffff00u) mask = 0xffffff00u;
    const uint32_t self = lwip_ntohl(info.ip.addr), network = self & mask, hosts = ~mask;
    char text[16], mask_text[16];
    inet_ntop(AF_INET, &(struct in_addr){ .s_addr = htonl(network) }, text, sizeof(text));
    inet_ntop(AF_INET, &(struct in_addr){ .s_addr = htonl(mask) }, mask_text, sizeof(mask_text));
    printf("Scanning %s, netmask %s\n", text, mask_text);

    int found = 0;
    for (uint32_t first = 1; first < hosts; first += ARP_BATCH) {
        uint32_t last = first + ARP_BATCH - 1;
        if (last > hosts - 1) last = hosts - 1;
        bool answered[ARP_BATCH] = { false };
        struct eth_addr macs[ARP_BATCH];
        for (int round = 0; round < 3; round++) {
            for (uint32_t h = first; h <= last; h++) {
                if (answered[h - first] || network + h == self) continue;
                job.request = true;
                job.ip.addr = lwip_htonl(network + h);
                esp_netif_tcpip_exec(arp_run, &job);
            }
            if (!wait_ms(round == 0 ? 40 : 80)) goto stopped;
            for (uint32_t h = first; h <= last; h++) {
                if (answered[h - first] || network + h == self) continue;
                job.request = false;
                job.ip.addr = lwip_htonl(network + h);
                esp_netif_tcpip_exec(arp_run, &job);
                if (job.found) { answered[h - first] = true; macs[h - first] = job.mac; }
            }
        }
        for (uint32_t h = first; h <= last; h++) {
            if (!answered[h - first]) continue;
            struct in_addr address = { .s_addr = lwip_htonl(network + h) };
            inet_ntop(AF_INET, &address, text, sizeof(text));
            const uint8_t *m = macs[h - first].addr;
            printf("%-15s %02x:%02x:%02x:%02x:%02x:%02x", text, m[0], m[1], m[2], m[3], m[4], m[5]);
            if (address.s_addr == info.gw.addr) printf("  gateway");
            bool any = false;
            for (int p = 0; p < port_count; p++) {
                if (eos_shell_wants_stop()) goto stopped;
                if (!port_open(address, ports[p], 300)) continue;
                printf("%s%u", any ? "," : "  open: ", ports[p]);
                any = true;
            }
            printf("\n");
            found++;
        }
    }
    inet_ntop(AF_INET, &(struct in_addr){ .s_addr = info.ip.addr }, text, sizeof(text));
    printf("%s  this board\n%d other host%s up\n", text, found, found == 1 ? "" : "s");
    return 0;
stopped:
    printf("stopped, %d host%s found\n", found, found == 1 ? "" : "s");
    return 1;
}
