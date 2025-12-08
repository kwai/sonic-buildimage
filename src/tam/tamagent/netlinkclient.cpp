#include "netlinkclient.h"
#include "packet_capturer.h"
#include <fcntl.h>
#include <logger.h>
#include <linux/rtnetlink.h>

using namespace std;

/**
 * @brief  Netlink Client configuration
 *
 */
const uint32_t NetlinkClient::DEFAULT_BUFFER_LEN = 9240; // raw_packet(9KB) + mod_header(24B) = 9216+24
const std::string NetlinkClient::MOD_FAMILY_ID = std::string("mod");

NetlinkClient::NetlinkClient(int rx_buff_size)
{
    m_sock = socket(AF_NETLINK, SOCK_RAW, NETLINK_GENERIC);
    if (m_sock < 0)
    {
        throw runtime_error("Failed to create TAM Netlink socket: " + string(strerror(errno)));
    }

    if (rx_buff_size > 0)
    {
        if (setsockopt(m_sock, SOL_SOCKET, SO_RCVBUF, &rx_buff_size, sizeof(rx_buff_size)) < 0)
        {
            throw runtime_error("Failed to set socket receive buffer size: " + string(strerror(errno)));
        }

        // SO_REUSEPORT is restricted to inet sockets in newer kernels
        // For netlink sockets, this option is not needed and will cause EOPNOTSUPP error
        // See kernel patch: "Restrict SO_REUSEPORT socket option to inet sockets"
    }

    memset(&srcAddr, 0, sizeof(srcAddr));
    srcAddr.nl_family = AF_NETLINK;
    srcAddr.nl_pid = 0;
    // Do not subscribe to all groups blindly; we will explicitly join
    // specific Generic Netlink multicast groups after resolving the family id.
    srcAddr.nl_groups = 0;

    if (bind(m_sock, (struct sockaddr *)&srcAddr, sizeof(srcAddr)) < 0)
    {
        throw runtime_error("Failed to bind socket to Netlink, nl_pid is " + to_string(srcAddr.nl_pid) + ", " + "err is " + string(strerror(errno)));
    }

    memset(&destAddr, 0, sizeof(destAddr));
    destAddr.nl_family = AF_NETLINK;
    destAddr.nl_pid = 0; // For kernel
    destAddr.nl_groups = 0;
}

NetlinkClient::~NetlinkClient()
{
    if (m_sock >= 0)
    {
        close(m_sock);
    }
}

int32_t NetlinkClient::getSockFd()
{
    return m_sock;
}

int32_t NetlinkClient::receiveFullMessage(char *message, int32_t len)
{
    return genlmsg_recv((uint8_t *)message, len);
}

void *NetlinkClient::genlmsg_alloc(uint32_t *size)
{
    uint8_t *buf;
    int32_t len;

    /*
     * attribute len
     * attr len = (nla_hdr + pad) + (payload(user data) + pad)
     */
    len = NLA_ALIGN(NLA_HDRLEN + (*size));
    /*
     * family msg len,
     * but actually we have NOT custom family header
     * family msg len = family_hdr + payload(attribute)
     */
    len += 0;
    /*
     * generic netlink msg len
     * genlmsg len = (genlhdr + pad) + payload(family msg)
     */
    len += GENL_HDRLEN;
    /*
     * netlink msg len
     * nlmsg len = (nlmsghdr + pad) + (payload(genlmsg) + pad)
     */
    len = NLMSG_SPACE(len);

    buf = (uint8_t *)malloc(len);
    if (!buf)
        return NULL;

    memset(buf, 0, len);
    *size = len;

    return buf;
}

void NetlinkClient::genlmsg_free(void *buf)
{
    if (buf)
        free(buf);
}

/**
 *
 * @param buf       the 'buf' is including the struct nlmsghdr,
 *                  struct genlmsghdr and struct nlattr
 * @param len       size of 'buf'
 * @return  >0      size of genlmsg
 *          <0      error occur
 */
int32_t NetlinkClient::genlmsg_recv(uint8_t *buf, uint32_t len)
{
    struct sockaddr_nl nladdr;
    struct msghdr msg;
    struct iovec iov;

    int32_t ret;

    nladdr.nl_family = AF_NETLINK;
    nladdr.nl_pid = getpid();
    nladdr.nl_groups = 0xffffffff;

    iov.iov_base = buf;
    iov.iov_len = len;

    msg.msg_name = (void *)&nladdr;
    msg.msg_namelen = sizeof(nladdr);
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = NULL;
    msg.msg_controllen = 0;
    msg.msg_flags = 0;
    ret = (int32_t)recvmsg(m_sock, &msg, 0);

    return ret;
}

int32_t NetlinkClient::genlmsg_send(uint16_t msg_type, uint8_t cmd,
                                    uint16_t attr_type, const void *attr, uint32_t attr_len)
{
    struct nlmsghdr *nlh;   // netlink message header
    struct genlmsghdr *glh; // generic netlink message header
    struct nlattr *nla;     // netlink attribute header

    struct sockaddr_nl nladdr;
    uint8_t *buf;
    uint32_t msg_len;

    uint32_t count;
    int32_t ret;

    if ((msg_type == 0) || (!attr) || (attr_len <= 0))
    {
        return -1;
    }

    msg_len = attr_len;
    buf = (uint8_t *)genlmsg_alloc((unsigned int *)&msg_len);
    if (!buf)
        return -1;

    nlh = (struct nlmsghdr *)buf;
    nlh->nlmsg_len = msg_len;
    nlh->nlmsg_type = msg_type;
    nlh->nlmsg_flags = NLM_F_REQUEST;
    nlh->nlmsg_seq = 0;
    nlh->nlmsg_pid = 0;

    glh = (struct genlmsghdr *)NLMSG_DATA(nlh);
    glh->cmd = cmd;
    glh->version = 1;

    nla = (struct nlattr *)GENLMSG_DATA(glh);
    nla->nla_type = attr_type;
    nla->nla_len = (uint16_t)(NLA_HDRLEN + attr_len);
    memcpy(NLA_DATA(nla), attr, attr_len);

    memset(&nladdr, 0, sizeof(nladdr));
    nladdr.nl_family = AF_NETLINK;

    count = 0;
    ret = 0;
    do
    {
        ret = (int32_t)sendto(m_sock, &buf[count], msg_len - count, 0,
                              (struct sockaddr *)&nladdr, sizeof(nladdr));
        if (ret < 0)
        {
            if (errno != EAGAIN)
            {
                count = -1;
                goto out;
            }
        }
        else
        {
            count += ret;
        }
    } while (count < msg_len);

out:
    genlmsg_free(buf);
    return count;
}

int32_t NetlinkClient::genlmsg_dispatch(struct nlmsghdr *nlmsghdr, uint32_t nlh_len,
                                        int32_t nlmsg_type, int32_t nla_type, uint8_t *buf, int32_t *len)
{
    struct nlmsghdr *nlh;
    struct genlmsghdr *glh;
    struct nlattr *nla;
    int32_t nla_len, l, i, ret = -1;

    if (!nlmsghdr || !buf || !len)
        return -1;

    if (nlmsg_type && (nlmsghdr->nlmsg_type != nlmsg_type))
        return -1;

    for (nlh = nlmsghdr; NLMSG_OK(nlh, nlh_len); nlh = NLMSG_NEXT(nlh, nlh_len))
    {
        /* The end of multipart message. */
        if (nlh->nlmsg_type == NLMSG_DONE)
        {
            ret = 0;
            break;
        }

        if (nlh->nlmsg_type == NLMSG_ERROR)
        {
            ret = -1;
            break;
        }

        glh = (struct genlmsghdr *)NLMSG_DATA(nlh);
        nla = (struct nlattr *)GENLMSG_DATA(glh);        // the first attribute
        nla_len = nlh->nlmsg_len - (int32_t)GENL_HDRLEN; // len of attributes
        for (i = 0; NLA_OK(nla, nla_len); nla = NLA_NEXT(nla, nla_len), ++i)
        {
            /* Match the family ID, copy the data to user */
            if (nla_type == nla->nla_type)
            {
                l = nla->nla_len - NLA_HDRLEN; // data length in one attribute
                *len = *len > l ? l : *len;
                memcpy(buf, NLA_DATA(nla), *len);
                ret = 0;
                break;
            }
        }
    }

    return ret;
}

int32_t NetlinkClient::getFamilyId(const char *family)
{
    void *sendbuf = NULL;
    uint16_t id;
    int32_t result = -1, rcv_len = 0, id_len = -1;
    uint32_t rcvbuf_len = 0;

    result = genlmsg_send(GENL_ID_CTRL, CTRL_CMD_GETFAMILY,
                          CTRL_ATTR_FAMILY_NAME, family, (uint32_t)strlen(family) + 1);
    if (result > 0)
    {
        rcvbuf_len = NetlinkClient::DEFAULT_BUFFER_LEN;
        sendbuf = genlmsg_alloc(&rcvbuf_len);
        if (!sendbuf)
            return -1;

        rcv_len = genlmsg_recv((uint8_t *)sendbuf, rcvbuf_len);
        if (rcv_len < 0)
            return rcv_len;

        id = 0;
        id_len = sizeof(id);
        genlmsg_dispatch((struct nlmsghdr *)sendbuf, rcv_len, 0, CTRL_ATTR_FAMILY_ID, (uint8_t *)&id, &id_len);

        genlmsg_free(sendbuf);

        return id > 0 ? id : -1;
    }
    return -1;
}

// join all multicast groups exposed by a Generic Netlink family name
int32_t NetlinkClient::join_family_mc_groups(const char *family)
{
    if (!family)
    {
        return -1;
    }

    void *sendbuf = NULL;
    int32_t result = -1, rcv_len = 0;
    uint32_t rcvbuf_len = 0;

    // Request family information
    result = genlmsg_send(GENL_ID_CTRL, CTRL_CMD_GETFAMILY,
                          CTRL_ATTR_FAMILY_NAME, family, (uint32_t)strlen(family) + 1);
    if (result <= 0)
    {
        SWSS_LOG_ERROR("join_family_mc_groups: genlmsg_send failed for family %s", family);
        return -1;
    }

    rcvbuf_len = NetlinkClient::DEFAULT_BUFFER_LEN;
    sendbuf = genlmsg_alloc(&rcvbuf_len);
    if (!sendbuf)
    {
        return -1;
    }

    rcv_len = genlmsg_recv((uint8_t *)sendbuf, rcvbuf_len);
    if (rcv_len < 0)
    {
        genlmsg_free(sendbuf);
        return -1;
    }

    // Traverse attributes to find CTRL_ATTR_MCAST_GROUPS
    struct nlmsghdr *nlh = (struct nlmsghdr *)sendbuf;
    struct genlmsghdr *glh = (struct genlmsghdr *)NLMSG_DATA(nlh);
    struct nlattr *nla = (struct nlattr *)GENLMSG_DATA(glh);
    int32_t nla_len = nlh->nlmsg_len - (int32_t)GENL_HDRLEN;

    int32_t joined = 0;
    for (int i = 0; NLA_OK(nla, nla_len); nla = NLA_NEXT(nla, nla_len), ++i)
    {
        if (nla->nla_type == CTRL_ATTR_MCAST_GROUPS)
        {
            // Nested groups
            int32_t rem = nla->nla_len - NLA_HDRLEN;
            struct nlattr *grp = (struct nlattr *)NLA_DATA(nla);
            for (; NLA_OK(grp, rem); grp = NLA_NEXT(grp, rem))
            {
                int32_t rem2 = grp->nla_len - NLA_HDRLEN;
                struct nlattr *ga = (struct nlattr *)NLA_DATA(grp);
                uint32_t grp_id = 0;
                const char *grp_name = NULL;
                for (; NLA_OK(ga, rem2); ga = NLA_NEXT(ga, rem2))
                {
                    if (ga->nla_type == CTRL_ATTR_MCAST_GRP_ID)
                    {
                        grp_id = *(uint32_t *)NLA_DATA(ga);
                    }
                    else if (ga->nla_type == CTRL_ATTR_MCAST_GRP_NAME)
                    {
                        grp_name = (const char *)NLA_DATA(ga);
                    }
                }

                if (grp_id)
                {
                    // Join this multicast group via setsockopt
                    if (setsockopt(m_sock, SOL_NETLINK, NETLINK_ADD_MEMBERSHIP, &grp_id, sizeof(grp_id)) == 0)
                    {
                        ++joined;
                        SWSS_LOG_NOTICE("Joined GENL mcast group: id=%u name=%s", grp_id, grp_name ? grp_name : "");
                    }
                    else
                    {
                        SWSS_LOG_ERROR("Failed to join GENL mcast group id=%u name=%s: %s", grp_id, grp_name ? grp_name : "", strerror(errno));
                    }
                }
            }
        }
    }

    genlmsg_free(sendbuf);
    return joined > 0 ? joined : 0;
}
