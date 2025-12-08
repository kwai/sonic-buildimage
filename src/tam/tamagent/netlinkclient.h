#ifndef NETLINK_CLIENT_H
#define NETLINK_CLIENT_H

#include <sys/socket.h>
#include <string.h>
#include <common.h>
#include <unistd.h>
#include <linux/netlink.h>
#include <linux/genetlink.h>

#define GENLMSG_DATA(glh)       ((void*)(((char*)glh) + GENL_HDRLEN))
#define NLA_DATA(nla)           ((void *)((char*)(nla) + NLA_HDRLEN))
#define NLA_NEXT(nla,len)       ((len) -= NLA_ALIGN((nla)->nla_len), \
                                      (struct nlattr*)(((char*)(nla)) + NLA_ALIGN((nla)->nla_len)))
#define NLA_OK(nla,len)         ((len) >= (int32_t)sizeof(struct nlattr) && \
                                    (nla)->nla_len >= sizeof(struct nlattr) && \
                                    (nla)->nla_len <= (len))

class NetlinkClient {
public:
    static const uint32_t NETLINK_HDR_LEN;
    static const uint32_t DEFAULT_BUFFER_LEN;
    static const string MOD_FAMILY_ID;

    NetlinkClient(int rx_buff_size = 0);
    virtual ~NetlinkClient();
    int32_t getSockFd();
    int32_t receiveFullMessage(char *message, int32_t len);
    int32_t getFamilyId(const char* family);
    int32_t join_family_mc_groups(const char* family);

private:
    int32_t m_sock;
    struct sockaddr_nl srcAddr, destAddr;
    struct nlmsghdr *nlh;
    struct iovec iov;
    struct msghdr msg;
    void *genlmsg_alloc(uint32_t *size);
    void genlmsg_free(void *buf);
    int32_t genlmsg_recv(uint8_t *buf, uint32_t len);
    int32_t genlmsg_send(uint16_t msg_type,uint8_t cmd, 
                uint16_t attr_type, const void *attr, uint32_t attr_len);
    int32_t genlmsg_dispatch(struct nlmsghdr *nlmsghdr, uint32_t nlh_len,
                            int32_t nlmsg_type, int32_t nla_type, uint8_t *buf, int32_t *len);
};

#endif
