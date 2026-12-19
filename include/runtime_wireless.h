#pragma once
#include <stdint.h>
/* API 1.9 controls; API 1.10 adds Wi-Fi mode and saved-network commands.
 * All requests/results are copied synchronously. No App pointer or
 * callback is retained. Only the App entry task may call these functions.
 * See Docs/RADIO.md for operation fields, units and lifecycle. */
#define WIRELESS_OK 0
#define WIRELESS_ERROR (-1)
#define WIRELESS_STOPPED (-2)
#define WIRELESS_INVALID (-3)
#define WIRELESS_BUSY (-4)
#define WIRELESS_AGAIN (-5)
#define WIRELESS_LIMIT (-6)
#define WIRELESS_DATA_MAX 244U
#define W_BLE_STATUS_DONE 14U
#define W_BLE_STATUS_TRUNCATED 4U
#define W_BLE_IO_DISPLAY_ONLY 0U
#define W_BLE_IO_DISPLAY_YESNO 1U
#define W_BLE_IO_KEYBOARD_ONLY 2U
#define W_BLE_IO_NONE 3U
#define W_BLE_IO_KEYBOARD_DISPLAY 4U
#define W_BLE_PASSKEY_INPUT 2
#define W_BLE_PASSKEY_DISPLAY 3
#define W_BLE_PASSKEY_CONFIRM 4
#define W_WIFI_SAVED_MAX 3U
#define W_WIFI_MODE_STA 1U
#define W_WIFI_MODE_AP 2U
#define W_WIFI_MODE_APSTA 3U
/* Names prefixed W_ avoid collisions with the private ESP-IDF enums. */
enum {
 W_WIFI_OPEN=1,W_WIFI_CLOSE,W_WIFI_STATUS,W_WIFI_CONNECT,W_WIFI_DISCONNECT,
 W_WIFI_SCAN_START,W_WIFI_SCAN_RESULT,W_WIFI_SET_POWER_SAVE,W_WIFI_SET_TX_POWER,
 W_WIFI_SET_CHANNEL,W_WIFI_SET_MAC,W_WIFI_SET_IPV4,W_WIFI_SET_HOSTNAME,
 W_WIFI_AP_CLIENTS,W_WIFI_SCAN_STOP,W_WIFI_SET_COUNTRY,W_WIFI_SET_PROTOCOL,W_WIFI_SET_BANDWIDTH,
 W_WIFI_SET_MODE,W_WIFI_SAVE_NETWORK,W_WIFI_RESTORE_NETWORK,W_WIFI_FORGET_NETWORK,W_WIFI_DISCOVERY,
 W_WIFI_SAVED_LIST,W_WIFI_SAVED_DELETE,W_WIFI_SAVED_CHECK
};
typedef struct {
 uint32_t op, mode;
 uint32_t channel, hidden, max_clients, auth; /* auth: 0=open, 1=WPA2-PSK */
 uint32_t index, active, dwell_ms;
 int32_t value; /* power save: 0=off,1=min,2=max; TX power: quarter dBm; discovery: TCP port or 0 to stop */
 uint8_t ssid[32], password[64], mac[6], reserved[2];
 uint32_t ssid_len, password_len;
 /* IPv4 octets in network order, independent of host integer endianness.
  * SET_IPV4 mode: 0=STA DHCP, 1=STA static. */
 uint8_t ip[4], netmask[4], gateway[4], dns[4];
 char hostname[32];
} RuntimeWifiRequest;
typedef struct {
 uint32_t mode, connected, has_ip, scanning, scan_count, scan_stored;
 uint32_t channel, auth, ssid_len, clients;
 int32_t rssi_dbm, tx_power, power_save, reason;
 uint8_t ssid[32], mac[6], bssid[6];
 uint8_t ip[4], netmask[4], gateway[4];
} RuntimeWifiResponse;

enum {
 W_BLE_OPEN=1,W_BLE_CLOSE,W_BLE_STATUS,W_BLE_EVENT,W_BLE_SCAN_START,W_BLE_SCAN_STOP,
 W_BLE_ADV_DATA,W_BLE_ADV_START,W_BLE_ADV_STOP,W_BLE_CONNECT,W_BLE_CONNECT_CANCEL,
 W_BLE_DISCONNECT,W_BLE_DISC_SERVICES,W_BLE_DISC_CHARACTERISTICS,W_BLE_DISC_DESCRIPTORS,
 W_BLE_READ,W_BLE_WRITE,W_BLE_WRITE_NO_RESPONSE,W_BLE_EXCHANGE_MTU,W_BLE_PAIR,
 W_BLE_PASSKEY,W_BLE_UPDATE_PARAMS,W_BLE_SERVER_VALUE,W_BLE_NOTIFY,W_BLE_INDICATE,
 W_BLE_SET_TX_POWER,W_BLE_UNPAIR,W_BLE_SET_NAME,W_BLE_SET_RANDOM_ADDRESS
};
enum {
 W_BLE_EV_SCAN=1,W_BLE_EV_SCAN_DONE,W_BLE_EV_CONNECT,W_BLE_EV_DISCONNECT,
 W_BLE_EV_SERVICE,W_BLE_EV_CHARACTERISTIC,W_BLE_EV_DESCRIPTOR,W_BLE_EV_READ,
 W_BLE_EV_WRITE,W_BLE_EV_NOTIFY,W_BLE_EV_SUBSCRIBE,W_BLE_EV_SERVER_WRITE,
 W_BLE_EV_MTU,W_BLE_EV_SECURITY,W_BLE_EV_PASSKEY,W_BLE_EV_ADV_DONE,
 W_BLE_EV_PARAMS,W_BLE_EV_INDICATE
};
typedef struct {
 uint32_t op, duration_ms, active, filter_duplicates;
 uint32_t address_type; /* NimBLE public=0, random=1; bytes are BLE little endian */
 uint8_t address[6], reserved[2];
 uint32_t handle, end_handle, length;
 uint32_t interval_min, interval_max, latency, supervision_timeout;
 /* GAP interval: 0.625ms scan/adv; connection: 1.25ms; timeout: 10ms.
  * ADV_DATA value=0 advertising,1 scan response; ADV_START value=0
  * connectable,1 nonconnectable. WRITE uses handle (also write CCCD here).
  * PASSKEY value=action from event, passkey numeric/display/confirm reply.
  * SET_TX_POWER value is ESP BLE power level enum 0..11 (-24..+9 dBm). */
 int32_t value;
 uint32_t passkey, server_security; /* OPEN: bit0=encrypted, bit1=authenticated read/write */
 char name[32]; /* OPEN optional; SET_NAME required */
 uint8_t data[WIRELESS_DATA_MAX];
} RuntimeBleRequest;
typedef struct {
 uint32_t ready, scanning, advertising, connected, handle, mtu;
 uint32_t busy, interval, latency, supervision_timeout;
 uint32_t event, status, length, dropped;
 uint32_t attr_handle, end_handle, properties, address_type;
 int32_t rssi_dbm;
 uint8_t own_address[6];
 uint8_t own_address_type, reserved0;
 uint8_t address[6], reserved[2], uuid[16]; /* UUID normalized to 128-bit LE */
 uint8_t data[WIRELESS_DATA_MAX];
} RuntimeBleResponse;

enum {
 W_NET_OPEN=1,W_NET_CLOSE,W_NET_CONNECT,W_NET_STATUS,W_NET_SEND,W_NET_RECEIVE,
 W_NET_BIND,W_NET_LISTEN,W_NET_ACCEPT,W_NET_DNS_START,W_NET_DNS_RESULT,
 W_NET_SHUTDOWN,W_NET_SET_OPTION
};
typedef struct {
 uint32_t op, socket, type; /* type: 1=TCP,2=UDP; four Runtime socket slots */
 uint32_t port, length;
 int32_t value; /* SHUTDOWN: 0=read,1=write,2=both; SET_OPTION: 0=off,1=on */
 uint8_t ip[4]; /* remote for connect/sendto, local for bind; 0.0.0.0=any */
 char hostname[64];
 uint8_t data[512];
} RuntimeNetRequest;
typedef struct {
 uint32_t socket, connected, port, length;
 int32_t error; /* native errno on socket errors; zero on success */
 uint8_t ip[4];
 uint8_t data[512];
} RuntimeNetResponse;
