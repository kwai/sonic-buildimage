#ifndef COMMON_H
#define COMMON_H

#include <producertable.h>

#include <tuple>
#include <unordered_map>
#include <stdexcept>
#include <boost/functional/hash.hpp>

#include <linux/if_ether.h>
#include <linux/filter.h>
#include <netpacket/packet.h>
#include <netinet/ip.h>
#include <netinet/ip6.h>
#include <netinet/udp.h>
#include <netinet/tcp.h>

using namespace std;

#define MAXIMUM_SNAPLEN		262144

/*
 *
 * https://www.tcpdump.org/linktypes/LINKTYPE_LINUX_SLL2.html
 * proto_type = data[0:2]
 * reserved = data[2:4]
 * iface_idx = data[4:8]
 * arphdr_type = data[8:10]
 * packet_type = data[10:11]
 * lladdr_len = data[11:12] # =6 for mac
 * lladdr = data[12:20] # first 6 bytes for macaddr
 * payload = data[20:]
 * We expect(ed) the protocol type (ethertype) to be the
 * first bytes before the payload. Here they are earlier.
 * proto_type = data[0:2]
 *
 * */

#define SLL_HDR_LEN     16              /* total header length */
#define SLL_ADDRLEN     8               /* length of address field */

struct sll_header {
        uint16_t sll_pkttype;           /* packet type */
        uint16_t sll_hatype;            /* link-layer address type */
        uint16_t sll_halen;             /* link-layer address length */
        uint8_t  sll_addr[SLL_ADDRLEN]; /* link-layer address */
        uint16_t sll_protocol;          /* protocol */
};

/*
 * A DLT_LINUX_SLL2 fake link-layer header.
 */
#define SLL2_HDR_LEN    20              /* total header length */

struct sll2_header {
        uint16_t sll2_protocol;                 /* protocol */
        uint16_t sll2_reserved_mbz;             /* reserved - must be zero */
        uint32_t sll2_if_index;                 /* 1-based interface index */
        uint16_t sll2_hatype;                   /* link-layer address type */
        uint8_t  sll2_pkttype;                  /* packet type */
        uint8_t  sll2_halen;                    /* link-layer address length */
        uint8_t  sll2_addr[SLL_ADDRLEN];        /* link-layer address */
};

#define MIN_PACKET_SIZE 42 // Ethernet(14) + IPv4(20) + UDP(8)
#define VLAN_MIN_PACKET_SIZE 46 // Ethernet(14) + VLAN(4) + IPv4(20) + UDP(8)

struct vlan_ethhdr {
    unsigned char	h_dest[ETH_ALEN];
    unsigned char	h_source[ETH_ALEN];
	__be16		h_vlan_proto;
	__be16		h_vlan_TCI;
	__be16		h_vlan_encapsulated_proto;
};

struct tcp_packet {
	struct iphdr ip;
	struct tcphdr tcp;
	char *payload;
};

struct udp_packet {
    struct iphdr ip;
    struct udphdr udp;
    char *payload;
};

// Ethernet(14) + VLAN(4) + IPv4(20) + UDP(8)
struct packet {
	// The headers all point to a location inside FRAME
	union {
		struct ether_header *eth;
		struct vlan_ethhdr *vlan;
	};
	union {
		struct tcp_packet *tcppacket;
		struct udp_packet *udppacket;
		struct {
			struct iphdr *ip;
			union {
				struct tcphdr *tcp;
				struct udphdr *udp;
			};
			char *payload;
		};
	};

	char *frame;
};

#define VLAN_ETH_HLEN   18

#define VLAN_TAG_LEN	4

struct vlan_tag {
	__be16 vlan_tci;		/* VLAN TCI */
	__be16 vlan_tpid;		/* ETH_P_8021Q */
};

// Broadcom Chip
// Ethernet(14) + VLAN(4) + IPv4(20) + UDP(8) + IPFIX(16) + PSAMPLE MOD(28)  = 90
#define BRCM_TAM_MOD_HEADER_SIZE 90

#define IPFIX_OFFSET 46
struct ipfixhdr {
    __be16 version;
    __be16 len;
    __be32 export_time;
    __be32 seq_num;
    __be32 domain_id;
};

// Ethernet(14) + VLAN(4) + IPv4(20) + UDP(8) + IPFIX(16) + PSAMPLE(12)
#define MOD_META_DATA_OFFSET 74

struct psamplehdr {
    __be16 template_id;
    __be16 len;
    __be64 observation_time_ns;

    // METDATA
    __be32 switch_id;
    __be16 egress_port;
    __be16 ingress_port;

    unsigned char ip_drop_reason;
    unsigned char mmu_drop_reason;

    __be16 user_meta_data;

#if __BYTE_ORDER == __LITTLE_ENDIAN
    unsigned int probe_idx:2;
    unsigned int color:2;
    unsigned int cos:4;
#elif __BYTE_ORDER == __BIG_ENDIAN
    unsigned int cos:4;
    unsigned int color:2;
    unsigned int probe_idx:2;
#else
# error	"Please fix <bits/endian.h>"
#endif
    unsigned char reserved;
    __be16 sample_len;
} __attribute__((packed));

// Ethernet(14) + VLAN(4) + IPv4(20) + UDP(8) + IPFIX(16) + PSAMPLE MOD(28)  = 90
// MOD HEADER : IPv4(20) + UDP(8) + IPFIX(16) + PSAMPLE MOD(28)  = 76

#define MOD_HEADER_LEN 72

struct mod_header {
    struct iphdr out_ip;
    struct udphdr out_udp;
    struct ipfixhdr ipfix;
    struct psamplehdr psample;
};

struct TamModData {
    uint16_t ingress_port;
    uint16_t egress_port;
    uint32_t drop_queue;
    uint32_t metadata;
    uint32_t counter;

    string ingress_port_str;
    string egress_port_str;

    struct timeval start_timestamp;
    struct timeval last_timestamp;
    struct timeval update_db_timestamp; // Update DB timestamp
    uint8_t update_db;  // Update DB flags, 0: don't update DB
                        //                  1: update DB
    uint8_t status;     // MOD DATA status option value : TAM_MOD_START/ACTIVE/INACTIVE/STOP;
    size_t hash;        // Counter DB name, eg: '"COUNTERS_TAM_DM:name'

    enum {
        TAM_MOD_START,
        TAM_MOD_ACTIVE,
        TAM_MOD_INACTIVE,
        TAM_MOD_STOP,
        TAM_MOD_NUM,
    };

};

#define TAM_STAGE_IFP "INGRESS"
#define TAM_STAGE_MMU "MMU"
#define TAM_STAGE_EFP "EGRESS"

struct TamModEntry {
    uint32_t saddr;
    uint32_t daddr;
    uint16_t sport;		/* source port */
    uint16_t dport;		/* destination port */
    uint32_t drop_reason;
    string drop_reason_str;
    uint32_t drop_count;    /* drop count from hardware - cumulative count for the flow */
    string protocol;
    string stage;      // ASIC stage flags option value: TAM_STAGE_IFP/MMU/EFP

    TamModEntry()
      :saddr(0)
      ,daddr(0)
      ,sport(0)
      ,dport(0)
      ,drop_reason(-1)
      ,drop_count(0)
      ,protocol("0")
      ,stage(TAM_STAGE_IFP) {

    }

    bool operator<(const TamModEntry& other) const
    {
        return std::tie(saddr, daddr, sport, dport, drop_reason, protocol) < std::tie(other.saddr, other.daddr, other.sport, other.dport, other.drop_reason, other.protocol);
    }

    bool operator==(const TamModEntry& other) const
    {
        return saddr == other.saddr
            && daddr == other.daddr
            && sport == other.sport
            && dport == other.dport
            && drop_reason == other.drop_reason
            && protocol == other.protocol;
    }

    size_t hash_value()
    {
        size_t seed = 0;

        boost::hash_combine(seed, saddr);
        boost::hash_combine(seed, daddr);
        boost::hash_combine(seed, sport);
        boost::hash_combine(seed, dport);
        boost::hash_combine(seed, drop_reason);
        boost::hash_combine(seed, protocol);
        boost::hash_combine(seed, stage);

        return seed;
    }
};

namespace std
{
    template <>
    struct hash<TamModEntry>
    {
        size_t operator()(const TamModEntry& e) const noexcept
        {
            size_t seed = 0;

            boost::hash_combine(seed, e.saddr);
            boost::hash_combine(seed, e.daddr);
            boost::hash_combine(seed, e.sport);
            boost::hash_combine(seed, e.dport);
            boost::hash_combine(seed, e.drop_reason);
            boost::hash_combine(seed, e.protocol);
            boost::hash_combine(seed, e.stage);

            return seed;
        }
    };
}

#endif // COMMON_H
