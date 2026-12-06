#include "captive_dns.h"

#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

/*
 * Minimal DNS responder for the setup AP: every A query is answered with the AP address,
 * so phones detect a captive portal and open the setup page by themselves.
 */

static const char *TAG = "dns";

#define DNS_PORT 53

static void dns_task(void *arg)
{
    (void)arg;
    const int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        ESP_LOGE(TAG, "socket failed");
        vTaskDelete(NULL);
        return;
    }
    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(DNS_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "bind failed");
        close(sock);
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "captive DNS on :53");

    static uint8_t buf[512];
    static const uint8_t ip[4] = {192, 168, 4, 1};
    while (true) {
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        const int n = recvfrom(sock, buf, sizeof(buf) - 16, 0, (struct sockaddr *)&from, &from_len);
        if (n < 12 || (buf[2] & 0x80)) {
            continue;   /* too short, or a response */
        }
        /* end of the first question: QNAME labels + QTYPE + QCLASS */
        int p = 12;
        while (p < n && buf[p] != 0) {
            p += buf[p] + 1;
        }
        p += 5;
        if (p > n) {
            continue;
        }
        const uint16_t qtype = (uint16_t)((buf[p - 4] << 8) | buf[p - 3]);

        buf[2] = 0x84 | (buf[2] & 0x01);    /* response, authoritative, keep RD */
        buf[3] = 0x00;                      /* no error */
        buf[4] = 0x00;
        buf[5] = 0x01;                      /* QDCOUNT 1 */
        buf[6] = 0x00;
        buf[7] = qtype == 1 ? 1 : 0;        /* ANCOUNT: answer A queries only */
        memset(&buf[8], 0, 4);              /* NSCOUNT, ARCOUNT */
        int len = p;
        if (qtype == 1) {
            const uint8_t answer[] = {0xC0, 0x0C, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x3C,
                                      0x00, 0x04, ip[0], ip[1], ip[2], ip[3]};
            memcpy(&buf[len], answer, sizeof(answer));
            len += sizeof(answer);
        }
        sendto(sock, buf, len, 0, (struct sockaddr *)&from, from_len);
    }
}

esp_err_t captive_dns_start(void)
{
    return xTaskCreate(dns_task, "dns", 3072, NULL, 4, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
