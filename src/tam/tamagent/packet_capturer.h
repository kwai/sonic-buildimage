#ifndef PACKET_CAPTURE_H
#define PACKET_CAPTURE_H

#include "common.h"

#include "tam_counter.h"
#include "event.h"
#include "configuration.h"
#include "netlinkclient.h"

#include <net/ethernet.h>
#include <netlink/netlink.h>
#include <netlink/attr.h>
#include <netlink/genl/genl.h>
#include <netlink/genl/ctrl.h>
#include <linux/net_dropmon.h>
#include <linux/net_dropmon.h>

using namespace std;

class PacketCapturer {
public:
    PacketCapturer(Configuration *configuration);
    virtual ~PacketCapturer();

    virtual bool startCapture();
    virtual void stopCapture();
};


class MrvlModPacketCapturer : public PacketCapturer
{
public:
        MrvlModPacketCapturer(Configuration *configuration);

        ~MrvlModPacketCapturer();

        bool startCapture();

        void stopCapture();

        void handleMessage(int sock, MrvlModPacketCapturer *capturer);

        int processPacket(uint8_t *pkt, uint32_t len);

        int processRawPacket(const uint8_t *data, uint32_t len, TamModEntry &entry);

        static void nlPacketCallback(evutil_socket_t fd, short events, void *arg);

private:
        void parseNestedPort(struct nlattr *attr, uint32_t &ifindex, std::string &ifname);

        void pktHexDump(const uint8_t *data, int len);

        struct nla_policy net_dm_policy[NET_DM_ATTR_MAX + 1];

        struct nla_policy net_dm_port_policy[NET_DM_ATTR_PORT_MAX + 1];

        static const string MOD_FAMILY_ID;

        unique_ptr<NetlinkClient> m_netlink;

        unique_ptr<EventHandler> m_event;

        std::shared_ptr<MODCounter> m_counter;

        Configuration *m_config;

        int m_rx_buff_sz;

        int m_family_id = -1;
};

#endif // PACKET_CAPTURE_H
