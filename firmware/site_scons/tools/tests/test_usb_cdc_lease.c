#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <furi_hal_usb_weave.h>
#include <furi_hal_usb_cdc.h>

static bool eps[8],tx_busy,fail_config;
static int32_t rx_size=-1;
static unsigned writes,reads,legacy_events;
static uint16_t last_write;
static uint8_t tx_copy[64];
const char* furi_hal_version_get_name_ptr(void){return "test";}
const char* furi_hal_version_get_device_name_ptr(void){return "test";}
static uint8_t connect_hw(bool on){return on;}
static bool config_hw(uint8_t ep,uint8_t type,uint16_t size){
    assert(size<=64);(void)type;
    if(fail_config && ep==0x82)return false;
    eps[ep&7]=true;return true;
}
static void deconfig_hw(uint8_t ep){eps[ep&7]=false;if((ep&7)==2)tx_busy=false;if((ep&7)==1)rx_size=-1;}
static int32_t write_hw(uint8_t ep,const void* b,uint16_t n){
    assert(ep==0x82&&n<=64);if(!eps[2]||tx_busy)return -1;
    if(n)memcpy(tx_copy,b,n);
    tx_busy=true;last_write=n;writes++;return n;
}
static int32_t read_hw(uint8_t ep,void* b,uint16_t n){
    assert(ep==1&&n==64);if(!eps[1]||rx_size<0)return -1;
    assert(rx_size<=64);memset(b,0x7a,rx_size);int32_t result=rx_size;rx_size=-1;reads++;return result;
}
static const struct usbd_driver driver={.connect=connect_hw,.ep_config=config_hw,.ep_deconfig=deconfig_hw,.ep_read=read_hw,.ep_write=write_hw};
static usbd_device dev={.driver=&driver};
static void legacy_state(void* ctx,CdcState state){(void)ctx;(void)state;legacy_events++;}
static void legacy_ctrl(void* ctx,CdcCtrlLine state){(void)ctx;(void)state;legacy_events++;}
static void legacy_rx(void* ctx){(void)ctx;legacy_events++;}
static void legacy_config(void* ctx,struct usb_cdc_line_coding* c){(void)ctx;(void)c;legacy_events++;}
static CdcCallbacks legacy={.state_callback=legacy_state,.ctrl_line_callback=legacy_ctrl,.rx_ep_callback=legacy_rx,.tx_ep_callback=legacy_rx,.config_callback=legacy_config};
static void configure(uint8_t cfg){
    assert(dev.config_callback(&dev,cfg)==usbd_ack);
    dev.status.device_cfg=cfg;dev.status.device_state=cfg?usbd_state_configured:usbd_state_addressed;
}
static usbd_respond control(uint8_t request,uint8_t direction,uint16_t idx,uint16_t value,uint16_t len){
    union {usbd_ctlreq req;uint8_t raw[sizeof(usbd_ctlreq)+16];} u={0};
    u.req.bmRequestType=USB_REQ_INTERFACE|USB_REQ_CLASS|direction;
    u.req.bRequest=request;u.req.wIndex=idx;u.req.wValue=value;u.req.wLength=len;
    if(request==USB_CDC_SET_LINE_CODING){const struct usb_cdc_line_coding c={.dwDTERate=9600,.bDataBits=8};memcpy(u.req.data,&c,sizeof(c));}
    return dev.control_callback(&dev,&u.req,NULL);
}
static void tx_complete(void){assert(tx_busy&&dev.endpoint[2]);tx_busy=false;dev.endpoint[2](&dev,usbd_evt_eptx,0x82);}
int main(void){
    uint8_t b[64]={0x9a};
    furi_hal_cdc_set_callbacks(0,&legacy,NULL);
    unsigned start=legacy_events;
    usb_weave_cdc.init(&dev,&usb_weave_cdc,NULL);
    assert(!furi_hal_weave_cdc_connected());
    fail_config=true;assert(dev.config_callback(&dev,1)==usbd_fail&&!eps[1]&&!eps[2]);fail_config=false;
    configure(1);assert(!furi_hal_weave_cdc_connected());
    assert(control(USB_CDC_SET_CONTROL_LINE_STATE,0,2,CdcCtrlLineDTR,0)==usbd_fail);
    assert(control(USB_CDC_SET_LINE_CODING,0,0,0,1)==usbd_fail);
    assert(control(USB_CDC_GET_LINE_CODING,0,0,0,7)==usbd_fail);
    assert(control(USB_CDC_SET_LINE_CODING,0,0,0,7)==usbd_ack);
    assert(control(USB_CDC_GET_LINE_CODING,USB_REQ_DIRECTION,0,0,7)==usbd_ack);
    assert(((struct usb_cdc_line_coding*)dev.status.data_ptr)->dwDTERate==9600);
    assert(furi_hal_cdc_get_port_settings(0)->dwDTERate!=9600);
    assert(control(USB_CDC_SET_CONTROL_LINE_STATE,0,0,CdcCtrlLineDTR,0)==usbd_ack);
    assert(furi_hal_weave_cdc_connected());
    furi_hal_cdc_set_callbacks(0,&legacy,NULL);assert(legacy_events==start);
    rx_size=64;assert(!furi_hal_cdc_receive(0,b,64)&&!reads);
    furi_hal_cdc_send(0,b,64);assert(!writes);
    assert(furi_hal_weave_cdc_receive(b,63)==-1&&!reads);
    assert(furi_hal_weave_cdc_receive(b,64)==64&&b[63]==0x7a&&reads==1);
    assert(furi_hal_weave_cdc_receive(b,64)==-1);
    rx_size=0;assert(furi_hal_weave_cdc_receive(b,64)==0);
    assert(furi_hal_weave_cdc_transmit(b,65)==-1&&!writes);
    tx_busy=true;assert(furi_hal_weave_cdc_transmit(b,64)==-1&&!writes);tx_busy=false;
    assert(furi_hal_weave_cdc_transmit(b,64)==64&&writes==1&&last_write==64&&tx_copy[63]==0x7a);
    assert(furi_hal_weave_cdc_transmit(b,1)==-1);
    tx_complete();assert(writes==2&&last_write==0&&tx_busy);
    assert(furi_hal_weave_cdc_transmit(b,1)==-1);tx_complete();assert(!tx_busy);
    assert(furi_hal_weave_cdc_transmit(b,1)==1&&writes==3);tx_complete();assert(writes==3);
    assert(control(USB_CDC_SET_CONTROL_LINE_STATE,0,0,0,0)==usbd_ack);
    assert(furi_hal_weave_cdc_transmit(b,1)==-2&&furi_hal_weave_cdc_receive(b,64)==-2);
    assert(control(USB_CDC_SET_CONTROL_LINE_STATE,0,0,CdcCtrlLineDTR,0)==usbd_ack);
    usb_weave_cdc.suspend(&dev);assert(!furi_hal_weave_cdc_connected());usb_weave_cdc.wakeup(&dev);assert(furi_hal_weave_cdc_connected());
    dev.status.device_cfg=0;dev.status.device_state=usbd_state_default;assert(!furi_hal_weave_cdc_connected());
    configure(1);assert(!furi_hal_weave_cdc_connected());
    assert(control(USB_CDC_SET_CONTROL_LINE_STATE,0,0,CdcCtrlLineDTR,0)==usbd_ack);
    assert(furi_hal_weave_cdc_transmit(b,64)==64);rx_size=64;
    usb_weave_cdc.deinit(&dev);assert(!eps[1]&&!eps[2]&&!dev.endpoint[2]&&!tx_busy&&rx_size==-1);
    assert(!furi_hal_weave_cdc_connected()&&legacy_events==start);
    usb_weave_cdc.init(&dev,&usb_weave_cdc,NULL);configure(1);assert(!furi_hal_weave_cdc_connected());
    assert(control(USB_CDC_SET_CONTROL_LINE_STATE,0,0,CdcCtrlLineDTR,0)==usbd_ack);
    assert(furi_hal_weave_cdc_receive(b,64)==-1&&furi_hal_weave_cdc_transmit(b,1)==1);tx_complete();
    usb_weave_cdc.deinit(&dev);
    usb_cdc_single.init(&dev,&usb_cdc_single,NULL);configure(1);usb_cdc_single.wakeup(&dev);
    assert(legacy_events>start);start=legacy_events;
    assert(control(USB_CDC_SET_CONTROL_LINE_STATE,0,0,CdcCtrlLineDTR,0)==usbd_ack&&legacy_events>start);
    usb_cdc_single.suspend(&dev);usb_cdc_single.deinit(&dev);
    puts("CDC HAL: endpoint errors, legacy isolation, line coding, DTR, RX backpressure, TX/ZLP, suspend/reset and fresh lease PASS (endpoint doubles)");
}
