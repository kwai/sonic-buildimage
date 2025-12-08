#include "packet_capturer.h"

#include <logger.h>
#include <schema.h>
#include <ipaddress.h>

using namespace std;

/*
 * PacketCapturer Base Methods
 *
 * */
PacketCapturer::PacketCapturer(Configuration *configuration)
{

}

PacketCapturer::~PacketCapturer()
{

}

bool PacketCapturer::startCapture()
{
    return true;
}

void PacketCapturer::stopCapture()
{

}

const std::string MrvlModPacketCapturer::MOD_FAMILY_ID = std::string("NET_DM");

MrvlModPacketCapturer::MrvlModPacketCapturer(Configuration *configuration):
    PacketCapturer(configuration),
    m_config(configuration)
{
    SWSS_LOG_ENTER();

    m_event.reset(new EventHandler());
    m_event->init();

    m_rx_buff_sz = 16 * 1024 * 1024; // 16 MB

    m_netlink = make_unique<NetlinkClient>(m_rx_buff_sz);

    memset(net_dm_policy, 0, sizeof(net_dm_policy));
    memset(net_dm_port_policy, 0, sizeof(net_dm_port_policy));

    net_dm_policy[NET_DM_ATTR_ALERT_MODE].type = NLA_U8;
    net_dm_policy[NET_DM_ATTR_PC].type = NLA_U64;
    net_dm_policy[NET_DM_ATTR_SYMBOL].type = NLA_STRING;
    net_dm_policy[NET_DM_ATTR_IN_PORT].type = NLA_NESTED;
    net_dm_policy[NET_DM_ATTR_TIMESTAMP].type = NLA_U64;
    net_dm_policy[NET_DM_ATTR_PROTO].type = NLA_U16;
    net_dm_policy[NET_DM_ATTR_PAYLOAD].type = NLA_UNSPEC;
    net_dm_policy[NET_DM_ATTR_TRUNC_LEN].type = NLA_U32;
    net_dm_policy[NET_DM_ATTR_ORIG_LEN].type = NLA_U32;
    net_dm_policy[NET_DM_ATTR_QUEUE_LEN].type = NLA_U32;
    net_dm_policy[NET_DM_ATTR_STATS].type = NLA_NESTED;
    net_dm_policy[NET_DM_ATTR_HW_STATS].type = NLA_NESTED;
    net_dm_policy[NET_DM_ATTR_ORIGIN].type = NLA_U16;
    net_dm_policy[NET_DM_ATTR_HW_TRAP_GROUP_NAME].type = NLA_STRING;
    net_dm_policy[NET_DM_ATTR_HW_TRAP_NAME].type = NLA_STRING;
    net_dm_policy[NET_DM_ATTR_HW_ENTRIES].type = NLA_NESTED;
    net_dm_policy[NET_DM_ATTR_HW_ENTRY].type = NLA_NESTED;
    net_dm_policy[NET_DM_ATTR_HW_TRAP_COUNT].type = NLA_U32;

    net_dm_port_policy[NET_DM_ATTR_PORT_NETDEV_IFINDEX].type = NLA_U32;
    net_dm_port_policy[NET_DM_ATTR_PORT_NETDEV_NAME].type = NLA_STRING;

    while (m_family_id < 0)
    {
        m_family_id = m_netlink->getFamilyId(MrvlModPacketCapturer::MOD_FAMILY_ID.c_str());
        if (m_family_id < 0)
        {
            SWSS_LOG_WARN("Netlink family %s not registered.",
                          MrvlModPacketCapturer::MOD_FAMILY_ID.c_str());
            sleep(30);
        }
    }

    m_netlink->join_family_mc_groups(MrvlModPacketCapturer::MOD_FAMILY_ID.c_str());

    int ret = m_event->addEvent(m_netlink->getSockFd(), EV_READ | EV_PERSIST, nlPacketCallback, this);
    if (!ret)
    {
        SWSS_LOG_ERROR("Failed to add event");
        return;
    }

    SWSS_LOG_NOTICE("MOD netlink family %s registered with id %d", MrvlModPacketCapturer::MOD_FAMILY_ID.c_str(), m_family_id);

    m_counter = std::make_shared<MODCounter>("MODCounter", m_config);
}

MrvlModPacketCapturer::~MrvlModPacketCapturer()
{
    SWSS_LOG_ENTER();
}

/*
 * @brief Start capturing
 *
 * @return void
 */
bool MrvlModPacketCapturer::startCapture()
{
    SWSS_LOG_ENTER();

    if (!m_event)
    {
        SWSS_LOG_ERROR("Event base is not initd");
        return false;
    }

    return m_event->startEventLoop();
}

/*
 * @brief Stop capturing
 *
 * @return void
 */
void MrvlModPacketCapturer::stopCapture()
{
    SWSS_LOG_ENTER();

    if (!m_event)
    {
        SWSS_LOG_ERROR("Event base is not initd");
        return;
    }

    m_event->stopEventLoop();
}

/*
 * @brief Main routine for GENETLINK message processing
 *
 * @param [in]  sock     - GENETLINK socket
 * @param [in]  capturer - capturer for further processing
 * @return void
 */
void MrvlModPacketCapturer::handleMessage(int sock, MrvlModPacketCapturer *capturer)
{
    SWSS_LOG_ENTER();

    int rcv_len = -1;
    int buf_len = NetlinkClient::DEFAULT_BUFFER_LEN;
    char *pkt_buf = nullptr;

    if (!capturer)
    {
        return;
    }

    if (sock < 0)
    {
        return;
    }

    if (sock != m_netlink->getSockFd())
    {
        SWSS_LOG_ERROR("event handle message socket mismatch: %d netlink %d", sock, m_netlink->getSockFd());
        return;
    }

    pkt_buf = new char[buf_len]();

    rcv_len = m_netlink->receiveFullMessage(pkt_buf, buf_len);
    if (rcv_len < 0)
    {
        SWSS_LOG_ERROR("event handle message netlink rcv error: %d", rcv_len);
        delete[] pkt_buf;
        return;
    }

    capturer->processPacket((uint8_t *)pkt_buf, rcv_len);

    delete[] pkt_buf;

    return;
}

/*
 * @brief Utility routine to parse nested port
 *
 * @param [in]   attr     - port attribute
 * @param [out]  ifindex  - ifindex of the port
 * @param [out]  ifname   - ifname of the port
 * @return void
 */
void MrvlModPacketCapturer::parseNestedPort(
    struct nlattr *attr,
    uint32_t &ifindex,
    std::string &ifname)
{
    struct nlattr *attrs[NET_DM_ATTR_PORT_MAX + 1];
    int err;

    err = nla_parse_nested(attrs, NET_DM_ATTR_PORT_MAX, attr, net_dm_port_policy);
    if (err)
        return;

    if (attrs[NET_DM_ATTR_PORT_NETDEV_IFINDEX])
    {
        ifindex = nla_get_u32(attrs[NET_DM_ATTR_PORT_NETDEV_IFINDEX]);
        SWSS_LOG_DEBUG("port ifindex: %d\n", ifindex);
    }

    if (attrs[NET_DM_ATTR_PORT_NETDEV_NAME])
    {
        ifname = nla_get_string(attrs[NET_DM_ATTR_PORT_NETDEV_NAME]);
        SWSS_LOG_DEBUG("port name: %s\n", ifname.c_str());
    }
}

/*
 * @brief Dump packet raw payload
 *
 * @param [in]  data - ponter to packet
 * @param [in]  len  - length of packet
 * @return void
 */
void MrvlModPacketCapturer::pktHexDump(const uint8_t *data, int len)
{
#define LINE_SIZE 512
    int rowsize = 16;
    int i, l, linelen, remaining;
    uint8_t ch;

    char line[LINE_SIZE] = {0};
    int pos = 0;

    remaining = len;
    for (i = 0; i < len; i += rowsize)
    {
        memset(line, 0, sizeof(line));
        pos = 0;

        linelen = min(remaining, rowsize);
        remaining -= linelen;

        for (l = 0; l < linelen; l++)
        {
            ch = data[l];
            pos += snprintf(&line[pos], sizeof(line) - pos, "%02X ", (uint32_t)ch);
        }

        data += linelen;

        SWSS_LOG_DEBUG("%s\n", line);
    }
}

/*
 * @brief Parse GENETLINK message, construct MOD entry and store to DB
 *
 * @param [in]  pkt - raw pkt with GENETLINK header
 * @param [in]  len - length of packet
 * @return processing result
 */
int MrvlModPacketCapturer::processPacket(uint8_t *pkt, uint32_t len)
{
    SWSS_LOG_ENTER();

    int ret = 0;
    bool has_raw_packet = false;
    uint8_t *raw_packet = nullptr;
    int raw_packet_len = 0;
    uint32_t ifindex = 0;
    char *trap_group_name = "";
    uint64_t ts = 0;
    char *trap_name = "";
    uint32_t trap_handle = 0;
    uint32_t orig_len = 0;
    uint32_t trunc_len = 0;
    struct genlmsghdr *glm = nullptr;
    struct nlattr *attrs[NET_DM_ATTR_MAX + 1];
    TamModEntry entry;
    TamModData mod_value;
    std::string ifname;

    auto nlm = reinterpret_cast<const struct nlmsghdr *>(pkt);

    if (nlm->nlmsg_type != m_family_id)
    {
        SWSS_LOG_INFO("genlmsghdr nlmsg_type=%d, mod_family_id=%d \n", nlm->nlmsg_type, m_family_id);
        return ret;
    }

    glm = (struct genlmsghdr *)nlmsg_data(nlm);

    SWSS_LOG_DEBUG("genlmsghdr info: cmd=%d,version=%d\n",
                   glm->cmd, glm->version);

    memset(attrs, 0, sizeof(attrs));
    ret = genlmsg_parse(reinterpret_cast<struct nlmsghdr *>(pkt),
                        0, attrs, NET_DM_ATTR_MAX, net_dm_policy);
    if (ret)
    {
        SWSS_LOG_ERROR("call genlmsg_parse failed, ret=%d\n", ret);
        return ret;
    }

    if (attrs[NET_DM_ATTR_IN_PORT])
    {
        parseNestedPort(attrs[NET_DM_ATTR_IN_PORT], ifindex, ifname);
    }

    if (attrs[NET_DM_ATTR_TIMESTAMP])
    {

        ts = nla_get_u64(attrs[NET_DM_ATTR_TIMESTAMP]);
        SWSS_LOG_DEBUG("timestamp: %ld sec\n", ts);
    }

    if (attrs[NET_DM_ATTR_HW_TRAP_GROUP_NAME])
    {
        trap_group_name = nla_get_string(attrs[NET_DM_ATTR_HW_TRAP_GROUP_NAME]);
        SWSS_LOG_DEBUG("drop at trap_group_name: %s\n", trap_group_name);
    }

    if (attrs[NET_DM_ATTR_HW_TRAP_NAME])
    {
        trap_name = nla_get_string(attrs[NET_DM_ATTR_HW_TRAP_NAME]);
        SWSS_LOG_DEBUG("drop at trap_name: %s \n", trap_name);
    }

    /* NET_DM doesn't has a suitable field to store MRVL SDK trap handle,
     * here use NET_DM_ATTR_HW_TRAP_COUNT to store it temporarily */
    if (attrs[NET_DM_ATTR_HW_TRAP_COUNT])
    {
        trap_handle = nla_get_u32(attrs[NET_DM_ATTR_HW_TRAP_COUNT]);
        SWSS_LOG_DEBUG("trap_handle: %d\n", trap_handle);
    }

    if (attrs[NET_DM_ATTR_PAYLOAD])
    {
        has_raw_packet = true;
        raw_packet = (uint8_t *)(nla_data(attrs[NET_DM_ATTR_PAYLOAD]));
        raw_packet_len = nla_len(attrs[NET_DM_ATTR_PAYLOAD]);

        SWSS_LOG_DEBUG("raw_packet_len: %d\n", raw_packet_len);
        pktHexDump(raw_packet, raw_packet_len);
    }

    if (attrs[NET_DM_ATTR_ORIG_LEN])
    {
        orig_len = nla_get_u32(attrs[NET_DM_ATTR_ORIG_LEN]);
        SWSS_LOG_DEBUG("orig_len: %d\n", orig_len);
    }

    if (attrs[NET_DM_ATTR_TRUNC_LEN])
    {
        trunc_len = nla_get_u32(attrs[NET_DM_ATTR_TRUNC_LEN]);
        SWSS_LOG_DEBUG("trunc_len: %d\n", trunc_len);
    }

    if (!has_raw_packet)
    {
        return ret;
    }

    ret = processRawPacket(raw_packet, raw_packet_len, entry);
    if (ret != 0)
    {
        return ret;
    }

    entry.drop_reason = trap_handle;
    entry.drop_reason_str = trap_name;
    entry.stage = TAM_STAGE_IFP;

    mod_value.ingress_port = (uint16_t)ifindex;
    mod_value.egress_port = 0;
    mod_value.drop_queue = 0;
    mod_value.metadata = 0;
    mod_value.last_timestamp.tv_sec = ts;
    mod_value.last_timestamp.tv_usec = 0;
    mod_value.counter = 1;

    mod_value.ingress_port_str = ifname;
    mod_value.egress_port_str = "";

    m_counter->addCounter(entry, mod_value);

    return ret;
}

/*
 * @brief Process raw packet and parse L3/L4 headers
 *
 * @param [in] data   - pointer to raw packet
 * @param [in] len    - length of raw packet
 * @param [in] entry  - MOD entry
 * @return processing result
 */
int MrvlModPacketCapturer::processRawPacket(const uint8_t *data, uint32_t len, TamModEntry &entry)
{
    SWSS_LOG_ENTER();

    int ret = 0;
    const struct vlan_ethhdr *vlan = nullptr;
    const struct iphdr *ip = nullptr;
    const struct tcphdr *tcp = nullptr;
    const struct udphdr *udp = nullptr;
    string protocol;

    auto eth = reinterpret_cast<const struct ether_header *>(data);

    if (data == nullptr)
    {
        SWSS_LOG_NOTICE("data is null.\n");
        return -1;
    }

    if (len < MIN_PACKET_SIZE)
    {
        SWSS_LOG_NOTICE("Invalid raw packet size: %d. Skipped.\n", len);
        return -1;
    }

    switch (ntohs(eth->ether_type))
    {
    case ETHERTYPE_IP:
        SWSS_LOG_DEBUG("Raw packet encapsulated ethernet type IPv4.");
        ip = reinterpret_cast<const struct iphdr *>(data + ETHER_HDR_LEN);
        break;
    case ETHERTYPE_IPV6:
        ret = -1;
        SWSS_LOG_DEBUG("Raw packet encapsulated ethernet type IPv6 is not supported.");
        break;
    case ETHERTYPE_VLAN:
        SWSS_LOG_DEBUG("Raw packet encapsulated ethernet type VLAN.");
        vlan = reinterpret_cast<const struct vlan_ethhdr *>(data);
        switch (ntohs(vlan->h_vlan_encapsulated_proto))
        {
        case ETHERTYPE_IP:
            SWSS_LOG_DEBUG("Raw packet Vlan encapsulated ethernet type IPv4.");
            ip = reinterpret_cast<const struct iphdr *>(data + VLAN_ETH_HLEN);
            break;
        case ETHERTYPE_IPV6:
            ret = -1;
            SWSS_LOG_NOTICE("Raw packet Vlan encapsulated ethernet type IPv6. Skipped.");
            break;
        default:
            ret = -1;
            SWSS_LOG_NOTICE("Other type is not supported.");
            break;
        }
        break;
    default:
        SWSS_LOG_NOTICE("Raw data invalid ethernet type(%d). Skipped.", ntohs(eth->ether_type));
        ret = -1;
        break;
    }

    if (ret < 0 || ip == nullptr)
    {
        return ret;
    }

    entry.saddr = ip->saddr;
    entry.daddr = ip->daddr;

    if (ip->protocol == IPPROTO_TCP)
    {
        tcp = reinterpret_cast<const struct tcphdr *>(((const char *)ip) + (ip->ihl << 2));
        entry.sport = ntohs(tcp->source);
        entry.dport = ntohs(tcp->dest);

        protocol = "TCP";
    }
    else if (ip->protocol == IPPROTO_UDP)
    {
        udp = reinterpret_cast<const struct udphdr *>(((const char *)ip) + (ip->ihl << 2));
        entry.sport = ntohs(udp->source);
        entry.dport = ntohs(udp->dest);

        protocol = "UDP";
    }
    else
    {
        SWSS_LOG_NOTICE("Unknown IP protocol: %d.", ip->protocol);
        protocol = to_string(ip->protocol);
    }

    entry.protocol = protocol;

    return ret;
}

/*
 * @brief Callback routine for GENETLINK events
 *
 * @param [in] fd     - GENETLINK socket
 * @param [in] events - events
 * @param [in] arg    - argument
 * @return void
 */
void MrvlModPacketCapturer::nlPacketCallback(evutil_socket_t fd, short events, void *arg)
{
    SWSS_LOG_ENTER();

    auto capturer = static_cast<MrvlModPacketCapturer *>(arg);
    capturer->handleMessage(fd, capturer);
}
