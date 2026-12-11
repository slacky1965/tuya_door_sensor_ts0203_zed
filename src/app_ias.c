#include "app_main.h"

static bool iasReportPending = false;
static ev_timer_event_t *iasReportTimerEvt = NULL;

static void app_iasSendPending(void);

static int32_t app_iasReportTimerCb(void *args) {
    iasReportTimerEvt = NULL;
    app_iasSendPending();
    return -1;
}

static void app_iasScheduleReport(uint32_t delay) {
    if (!iasReportTimerEvt) {
        iasReportTimerEvt = TL_ZB_TIMER_SCHEDULE(app_iasReportTimerCb, NULL, delay);
        if (!iasReportTimerEvt) {
            APP_DEBUG(UART_PRINTF_MODE, "Unable to schedule IAS report\r\n");
        }
    }
}

static status_t fillIASAddress(epInfo_t* pdstEpInfo) {
    u16 len;
    u8 zoneState;

    memset((u8 *)pdstEpInfo, 0, sizeof(epInfo_t));

    status_t status = zcl_getAttrVal(APP_ENDPOINT1, ZCL_CLUSTER_SS_IAS_ZONE, ZCL_ATTRID_ZONE_STATE, &len, &zoneState);
    if (status != ZCL_STA_SUCCESS) {
        return status;
    }

    pdstEpInfo->dstEp = APP_ENDPOINT1;
    pdstEpInfo->profileId = HA_PROFILE_ID;

    if (zoneState&ZONE_STATE_ENROLLED) { //device enrolled
        pdstEpInfo->dstAddrMode = APS_LONG_DSTADDR_WITHEP;
        status = zcl_getAttrVal(APP_ENDPOINT1, ZCL_CLUSTER_SS_IAS_ZONE, ZCL_ATTRID_IAS_CIE_ADDR, &len, (u8*)&pdstEpInfo->dstAddr.extAddr);
    }
    else {
        pdstEpInfo->dstAddrMode = APS_SHORT_DSTADDR_WITHEP;
        pdstEpInfo->dstAddr.shortAddr = 0x0000;
    }
    return status;
}

static void app_iasSendPending(void) {
    uint16_t len;
    epInfo_t dstEpInfo;
    zoneStatusChangeNoti_t statusChangeNotification;

    if (!iasReportPending || !zb_isDeviceJoinedNwk()) {
        return;
    }

    if (fillIASAddress(&dstEpInfo) != ZCL_STA_SUCCESS ||
        zcl_getAttrVal(APP_ENDPOINT1, ZCL_CLUSTER_SS_IAS_ZONE, ZCL_ATTRID_ZONE_STATUS,
                       &len, (u8*)&statusChangeNotification.zoneStatus) != ZCL_STA_SUCCESS ||
        zcl_getAttrVal(APP_ENDPOINT1, ZCL_CLUSTER_SS_IAS_ZONE, ZCL_ATTRID_ZONE_ID,
                       &len, &statusChangeNotification.zoneId) != ZCL_STA_SUCCESS) {
        APP_DEBUG(UART_PRINTF_MODE, "Unable to read IAS attributes\r\n");
        app_iasScheduleReport(TIMEOUT_1MIN);
        return;
    }

    statusChangeNotification.extStatus = 0;
    statusChangeNotification.delay = 0;

    status_t status = zcl_iasZone_statusChangeNotificationCmd(APP_ENDPOINT1, &dstEpInfo, TRUE, &statusChangeNotification);
    if (status == ZCL_STA_SUCCESS) {
        iasReportPending = false;
    } else {
        APP_DEBUG(UART_PRINTF_MODE, "Unable to send IAS report: 0x%02x\r\n", status);
        app_iasScheduleReport(TIMEOUT_1MIN);
    }
}

void door_ias(bool open) {
    uint16_t len;
    uint16_t zoneStatus;

    if (zcl_getAttrVal(APP_ENDPOINT1, ZCL_CLUSTER_SS_IAS_ZONE, ZCL_ATTRID_ZONE_STATUS,
                       &len, (u8*)&zoneStatus) != ZCL_STA_SUCCESS) {
        APP_DEBUG(UART_PRINTF_MODE, "Unable to read IAS zone status\r\n");
        return;
    }

    if (open) {
        zoneStatus |= ZONE_STATUS_BIT_ALARM1;
    } else {
        zoneStatus &= ~ZONE_STATUS_BIT_ALARM1;
    }

    if (zcl_setAttrVal(APP_ENDPOINT1, ZCL_CLUSTER_SS_IAS_ZONE, ZCL_ATTRID_ZONE_STATUS,
                       (u8*)&zoneStatus) != ZCL_STA_SUCCESS) {
        APP_DEBUG(UART_PRINTF_MODE, "Unable to update IAS zone status\r\n");
        return;
    }

    iasReportPending = true;
    app_iasSendPending();
}

void app_iasResync(void) {
    iasReportPending = true;
    if (iasReportTimerEvt) {
        TL_ZB_TIMER_CANCEL(&iasReportTimerEvt);
    }
    app_iasScheduleReport(TIMEOUT_1SEC);
}

