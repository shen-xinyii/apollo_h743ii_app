/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * LAN8720 (RMII) ethernet bring-up demo for the Apollo STM32H743II.
 *
 * What it does:
 *   1. Waits for the ethernet interface to come up (PHY link established).
 *   2. Obtains an IPv4 address via DHCP and prints the leased address,
 *      netmask and gateway over the serial console.
 *   3. Then idles -- ICMPv4 echo (ping) is answered by the Zephyr network
 *      stack automatically, so pinging the printed address from a host on the
 *      same subnet just works.
 *
 * The DHCP client is started automatically by the net_config library
 * (CONFIG_NET_DHCPV4=y + CONFIG_NET_CONFIG_SETTINGS=y in prj.conf).
 */

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <zephyr/net/net_if.h>
#include <zephyr/net/net_core.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/net_event.h>
#include <zephyr/net/ethernet.h>
#include <zephyr/net/net_ip.h>

/* Events we care about: link up/down and IPv4 address assignment. */
#define IFACE_EVENTS  (NET_EVENT_IF_UP | NET_EVENT_IF_DOWN)
#define IPV4_EVENTS   (NET_EVENT_IPV4_ADDR_ADD)

static struct net_mgmt_event_callback iface_cb;
static struct net_mgmt_event_callback ipv4_cb;

/* Signalled once the interface is up so main() can print a summary. */
static K_SEM_DEFINE(iface_up, 0, 1);

/* Signalled once DHCP has assigned an IPv4 address to the interface. */
static K_SEM_DEFINE(ipv4_assigned, 0, 1);

static void print_mac(struct net_if *iface)
{
	struct net_linkaddr *ll = net_if_get_link_addr(iface);

	if (ll == NULL || ll->len == 0U) {
		printk("MAC address: <not set>\n");
		return;
	}

	printk("MAC address: %02X:%02X:%02X:%02X:%02X:%02X\n",
	       ll->addr[0], ll->addr[1], ll->addr[2],
	       ll->addr[3], ll->addr[4], ll->addr[5]);
}

static void print_ipv4(struct net_if *iface)
{
	char buf[NET_IPV4_ADDR_LEN];
	bool printed = false;

	if (iface->config.ip.ipv4 == NULL) {
		printk("IPv4 address: <none yet>\n");
		return;
	}

	for (int i = 0; i < NET_IF_MAX_IPV4_ADDR; i++) {
		struct net_if_addr *ua = &iface->config.ip.ipv4->unicast[i].ipv4;

		if (!ua->is_used) {
			continue;
		}

		net_addr_ntop(AF_INET, &ua->address.in_addr, buf, sizeof(buf));
		printk("IPv4 address: %s%s\n", buf,
		       ua->addr_type == NET_ADDR_DHCP ? " (DHCP)" : "");

		net_addr_ntop(AF_INET,
			      &iface->config.ip.ipv4->unicast[i].netmask,
			      buf, sizeof(buf));
		printk("IPv4 netmask: %s\n", buf);

		printed = true;
	}

	net_addr_ntop(AF_INET, &iface->config.ip.ipv4->gw, buf, sizeof(buf));
	printk("IPv4 gateway: %s\n", buf);

	if (!printed) {
		printk("IPv4 address: <none yet>\n");
	}
}

static void iface_event_handler(struct net_mgmt_event_callback *cb,
				uint64_t mgmt_event, struct net_if *iface)
{
	switch (mgmt_event) {
	case NET_EVENT_IF_UP:
		printk("Ethernet interface is UP\n");
		k_sem_give(&iface_up);
		break;
	case NET_EVENT_IF_DOWN:
		printk("Ethernet interface is DOWN (check cable / PHY link)\n");
		break;
	default:
		break;
	}
}

static void ipv4_event_handler(struct net_mgmt_event_callback *cb,
			       uint64_t mgmt_event, struct net_if *iface)
{
	if (mgmt_event == NET_EVENT_IPV4_ADDR_ADD) {
		char buf[NET_IPV4_ADDR_LEN];
		struct net_if_addr *if_addr = cb->info;

		if (if_addr != NULL) {
			net_addr_ntop(AF_INET, &if_addr->address.in_addr,
				      buf, sizeof(buf));
			printk("IPv4 address assigned (DHCP): %s\n", buf);
			k_sem_give(&ipv4_assigned);
		}
	}
}

int main(void)
{
	struct net_if *iface = net_if_get_default();

	printk("\n=== LAN8720 RMII ethernet demo (STM32H743II) ===\n");

	if (iface == NULL) {
		printk("No network interface found -- is the MAC enabled?\n");
		return 0;
	}

	/* Register management-event callbacks before the interface comes up so
	 * we do not miss the transition.
	 */
	net_mgmt_init_event_callback(&iface_cb, iface_event_handler,
				     IFACE_EVENTS);
	net_mgmt_add_event_callback(&iface_cb);

	net_mgmt_init_event_callback(&ipv4_cb, ipv4_event_handler,
				     IPV4_EVENTS);
	net_mgmt_add_event_callback(&ipv4_cb);

	/* Print the MAC right away; it is assigned by the driver at init and is
	 * available regardless of link state.
	 */
	print_mac(iface);

	/* If the link is already up (fast PHY negotiation), don't block. */
	if (net_if_is_up(iface)) {
		k_sem_give(&iface_up);
	}

	printk("Waiting for PHY link...\n");
	if (k_sem_take(&iface_up, K_SECONDS(30)) != 0) {
		printk("Link did not come up within 30 s -- continuing anyway.\n"
		       "Check the cable, the PHY address (reg in the overlay), "
		       "and the RMII 50 MHz REF_CLK.\n");
	}

	/* Wait for DHCP to lease an IPv4 address. The net_config library starts
	 * the DHCP client automatically; the discover/offer/request/ack exchange
	 * usually completes within a few seconds.
	 */
	printk("Requesting IPv4 address via DHCP...\n");
	if (k_sem_take(&ipv4_assigned, K_SECONDS(30)) != 0) {
		printk("No DHCP lease within 30 s -- is a DHCP server reachable?\n");
	}

	print_ipv4(iface);

	printk("\nReady. Ping me from a host on the same subnet using the\n");
	printk("IPv4 address printed above.\n\n");

	/* Nothing more to do -- the stack answers pings on its own. */
	while (1) {
		k_sleep(K_FOREVER);
	}

	return 0;
}
