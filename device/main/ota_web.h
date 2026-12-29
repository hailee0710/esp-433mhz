#pragma once
#include "esp_app_format.h"
#include "esp_app_desc.h"
#include "app_flags.h"
#include "tx_test.h"

static esp_err_t ota_busy_error(httpd_req_t *request) {
    httpd_resp_set_status(request,"409 Conflict");
    httpd_resp_set_type(request,"text/plain; charset=utf-8");
    return httpd_resp_sendstr(request,"Đang bận, thử lại sau.");
}

static void ota_reboot(void *context) {
    delayms(1000);
    esp_restart();
}

static esp_err_t receive_ota(httpd_req_t *request) {
    if (!httpd_req_get_hdr_value_len(request,"X-Fan"))
        return httpd_resp_send_err(request,HTTPD_400_BAD_REQUEST,"Missing upload header");
    xSemaphoreTake(lock,portMAX_DELAY);
    bool busy=tx_hold_active || restoring || backing_up || ota_busy;
    xSemaphoreGive(lock);
    if (busy) return ota_busy_error(request);
    const esp_partition_t *target=esp_ota_get_next_update_partition(NULL);
    const size_t prefix=sizeof(esp_image_header_t)+sizeof(esp_image_segment_header_t)+sizeof(esp_app_desc_t);
    if (!target || request->content_len<prefix || request->content_len>target->size)
        return httpd_resp_send_err(request,HTTPD_400_BAD_REQUEST,"Invalid app image size");

    uint8_t buffer[1024];
    size_t received=0;
    while (received<prefix) {
        int n=httpd_req_recv(request,(char*)buffer+received,prefix-received);
        if (n<=0) return httpd_resp_send_err(request,HTTPD_400_BAD_REQUEST,"Incomplete app header");
        received+=n;
    }
    esp_image_header_t header;
    esp_app_desc_t descriptor;
    memcpy(&header,buffer,sizeof header);
    memcpy(&descriptor,buffer+sizeof header+sizeof(esp_image_segment_header_t),sizeof descriptor);
    if (header.magic!=ESP_IMAGE_HEADER_MAGIC || header.chip_id!=ESP_CHIP_ID_ESP32C3 ||
        descriptor.magic_word!=ESP_APP_DESC_MAGIC_WORD ||
        strncmp(descriptor.project_name,esp_app_get_description()->project_name,sizeof descriptor.project_name))
        return httpd_resp_send_err(request,HTTPD_400_BAD_REQUEST,"Choose a Fan-C3 app-only binary");

    xSemaphoreTake(lock,portMAX_DELAY);
    if (tx_hold_active || restoring || backing_up || ota_busy) {
        xSemaphoreGive(lock);
        return ota_busy_error(request);
    }
    ota_busy=true;
    if (active && !background) {
        ota_busy=false;
        xSemaphoreGive(lock);
        return httpd_resp_send_err(request,HTTPD_400_BAD_REQUEST,"Stop the capture first");
    }
    stop();
    xSemaphoreGive(lock);

    esp_ota_handle_t update;
    esp_err_t result=esp_ota_begin(target,OTA_WITH_SEQUENTIAL_WRITES,&update);
    if (result==ESP_OK) {
        result=esp_ota_write(update,buffer,received);
        while (result==ESP_OK && received<request->content_len) {
            size_t remaining=request->content_len-received;
            int n=httpd_req_recv(request,(char*)buffer,remaining<sizeof buffer?remaining:sizeof buffer);
            if (n<=0) {result=ESP_FAIL;break;}
            result=esp_ota_write(update,buffer,n);
            received+=n;
        }
        if (result==ESP_OK) result=esp_ota_end(update);
        else esp_ota_abort(update);
    }
    if (result==ESP_OK) result=esp_ota_set_boot_partition(target);
    if (result!=ESP_OK) {
        xSemaphoreTake(lock,portMAX_DELAY);
        ota_busy=false;
        listen_background();
        xSemaphoreGive(lock);
        ESP_LOGE("fan","OTA rejected: %s",esp_err_to_name(result));
        return httpd_resp_send_err(request,HTTPD_400_BAD_REQUEST,"Upload failed. Running firmware unchanged.");
    }
    esp_err_t sent=httpd_resp_sendstr(request,"OTA accepted. Restarting.");
    if (xTaskCreate(ota_reboot,"ota_reboot",2048,NULL,5,NULL)!=pdPASS) esp_restart();
    return sent;
}
