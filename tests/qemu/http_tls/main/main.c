// SPDX-License-Identifier: GPL-3.0-only
// Standalone ESP32-C3 QEMU bench for the production HTTP(S) action transport.
#include "access_http_send.h"
#include "bench_config.h"
#include "esp_eth.h"
#include "esp_eth_mac_openeth.h"
#include "esp_eth_netif_glue.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <sys/time.h>
#include <string.h>

static TaskHandle_t main_handle;
#if BENCH_PLAINTEXT_MAX
static char maximum_url[1025];
static char maximum_url_empty_headers[1025];
static char maximum_headers[1025];
static char maximum_body[2049];
#endif
static void ip_ready(void *arg,esp_event_base_t base,int32_t id,void *data){xTaskNotifyGive(main_handle);}

__attribute__((noinline)) static int request(const char *url, const char *method,
                                             char *headers, const char *body) {
    // Match the native worker frame (compiled stack measurement recorded separately).
    volatile char request_workspace[424];
    memset((void*)request_workspace,0,sizeof(request_workspace));
    int code=access_http_send(url,method,headers,body,3000);
    asm volatile ("" : : "r" (request_workspace) : "memory");
    return code;
}
static void benchmark(void *context) {
#if BENCH_PLAINTEXT_MAX
    (void)context;
    strcpy(maximum_url,"http://10.0.2.100:8081/");
    size_t path_prefix=strlen(maximum_url);
    memset(maximum_url+path_prefix,'p',sizeof(maximum_url)-path_prefix-1u);
    maximum_url[sizeof(maximum_url)-1u]=0;
    strcpy(maximum_url_empty_headers,"http://10.0.2.100:8082/");
    path_prefix=strlen(maximum_url_empty_headers);
    memset(maximum_url_empty_headers+path_prefix,'p',sizeof(maximum_url_empty_headers)-path_prefix-1u);
    maximum_url_empty_headers[sizeof(maximum_url_empty_headers)-1u]=0;
    memcpy(maximum_headers,"X-Test: ",8);
    memset(maximum_headers+8,'h',sizeof(maximum_headers)-9u);
    maximum_headers[sizeof(maximum_headers)-1u]=0;
    memset(maximum_body,'x',sizeof(maximum_body)-1u);
    maximum_body[sizeof(maximum_body)-1u]=0;
    size_t before=heap_caps_get_free_size(MALLOC_CAP_8BIT);
    ESP_ERROR_CHECK(heap_caps_monitor_local_minimum_free_size_start());
    int code=request(maximum_url,"POST",maximum_headers,maximum_body);
    size_t minimum=heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);
    ESP_ERROR_CHECK(heap_caps_monitor_local_minimum_free_size_stop());
    printf("MEASURE plaintext-max code=%d before=%u minimum=%u after=%u stack_free=%u\n",
        code,(unsigned)before,(unsigned)minimum,(unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
        (unsigned)uxTaskGetStackHighWaterMark(NULL));
    before=heap_caps_get_free_size(MALLOC_CAP_8BIT);
    ESP_ERROR_CHECK(heap_caps_monitor_local_minimum_free_size_start());
    char empty_headers[1]={0};
    code=request(maximum_url_empty_headers,"DELETE",empty_headers,"");
    minimum=heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);
    ESP_ERROR_CHECK(heap_caps_monitor_local_minimum_free_size_stop());
    printf("MEASURE plaintext-max-empty-headers code=%d before=%u minimum=%u after=%u stack_free=%u\n",
        code,(unsigned)before,(unsigned)minimum,(unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
        (unsigned)uxTaskGetStackHighWaterMark(NULL));
    puts("BENCH_DONE"); fflush(stdout); vTaskDelete(NULL);
#else
    const char *urls[]={"http://10.0.2.100:8081/test","https://10.0.2.100:8443/test","https://10.0.2.101:8444/test"};
    for (unsigned i=0;i<3;i++){
        size_t before=heap_caps_get_free_size(MALLOC_CAP_8BIT);
        ESP_ERROR_CHECK(heap_caps_monitor_local_minimum_free_size_start());
        char headers[]="Content-Type: text/plain";
        int code=request(urls[i],"POST",headers,"synthetic");
        size_t minimum=heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);
        ESP_ERROR_CHECK(heap_caps_monitor_local_minimum_free_size_stop());
        printf("MEASURE transport=%s code=%d before=%u minimum=%u after=%u stack_free=%u\n",
            i==2?"https-wrong-name":i?"https":"http",code,(unsigned)before,(unsigned)minimum,
            (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),(unsigned)uxTaskGetStackHighWaterMark(NULL));
        fflush(stdout);
    }
    puts("BENCH_DONE");
    fflush(stdout);
    vTaskDelete(NULL);
#endif
}
void app_main(void) {
    struct timeval tv={.tv_sec=BENCH_EPOCH}; settimeofday(&tv,NULL);
    main_handle=xTaskGetCurrentTaskHandle();
    ESP_ERROR_CHECK(esp_netif_init()); ESP_ERROR_CHECK(esp_event_loop_create_default());
    eth_phy_config_t phy_cfg=ETH_PHY_DEFAULT_CONFIG(); phy_cfg.reset_gpio_num=-1;
    eth_mac_config_t mac_cfg=ETH_MAC_DEFAULT_CONFIG();
    esp_eth_mac_t *mac=esp_eth_mac_new_openeth(&mac_cfg);
    esp_eth_phy_t *phy=esp_eth_phy_new_generic(&phy_cfg);
    esp_eth_config_t cfg=ETH_DEFAULT_CONFIG(mac,phy);
    esp_eth_handle_t eth=NULL; ESP_ERROR_CHECK(esp_eth_driver_install(&cfg,&eth));
    esp_netif_config_t ncfg=ESP_NETIF_DEFAULT_ETH();
    esp_netif_t *ni=esp_netif_new(&ncfg);
    ESP_ERROR_CHECK(esp_netif_attach(ni,esp_eth_new_netif_glue(eth)));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_ETH_GOT_IP,ip_ready,NULL));
    ESP_ERROR_CHECK(esp_eth_start(eth));
    if(!ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(20000))){puts("BENCH_NO_IP");return;}
    xTaskCreate(benchmark,"http-bench",BENCH_STACK_BYTES,NULL,3,NULL);
    vTaskSuspend(NULL);
}
