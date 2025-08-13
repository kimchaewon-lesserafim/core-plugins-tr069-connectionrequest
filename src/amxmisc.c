/****************************************************************************
**
** SPDX-License-Identifier: BSD-2-Clause-Patent
**
** SPDX-FileCopyrightText: Copyright (c) 2025 Inango
**
** Redistribution and use in source and binary forms, with or
** without modification, are permitted provided that the following
** conditions are met:
**
** 1. Redistributions of source code must retain the above copyright
** notice, this list of conditions and the following disclaimer.
**
** 2. Redistributions in binary form must reproduce the above
** copyright notice, this list of conditions and the following
** disclaimer in the documentation and/or other materials provided
** with the distribution.
**
** Subject to the terms and conditions of this license, each
** copyright holder and contributor hereby grants to those receiving
** rights under this license a perpetual, worldwide, non-exclusive,
** no-charge, royalty-free, irrevocable (except for failure to
** satisfy the conditions of this license) patent license to make,
** have made, use, offer to sell, sell, import, and otherwise
** transfer this software, where such license applies only to those
** patent claims, already acquired or hereafter acquired, licensable
** by such copyright holder or contributor that are necessarily
** infringed by:
**
** (a) their Contribution(s) (the licensed copyrights of copyright
** holders and non-copyrightable additions of contributors, in
** source or binary form) alone; or
**
** (b) combination of their Contribution(s) with the work of
** authorship to which such Contribution(s) was added by such
** copyright holder or contributor, if, at the time the Contribution
** is added, such addition causes such combination to be necessarily
** infringed. The patent license shall not apply to any other
** combinations which include the Contribution.
**
** Except as expressly stated above, no rights or licenses from any
** copyright holder or contributor is granted under this license,
** whether expressly, by implication, estoppel or otherwise.
**
** DISCLAIMER
**
** THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND
** CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
** INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
** MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
** DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDERS OR
** CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
** SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
** LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF
** USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED
** AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
** LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
** ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
** POSSIBILITY OF SUCH DAMAGE.
**
****************************************************************************/

#include <string.h>
#include <amxc/amxc.h>
#include <amxc/amxc_macros.h>
#include <amxp/amxp.h>
#include <amxd/amxd_object.h>
#include <amxd/amxd_path.h>
#include <amxb/amxb.h>
#include <amxm/amxm.h>
#include <arpa/inet.h>

#define UBUS_SOCK_URL_MAX_LEN (1024)
#define UBUS_BE_URL_MAX_LEN (1024)
#define ME "AMXMISC"
#define FIREWALL_UPNP_ID "tr069_connectionrequest"
#define FIREWALL_UPNP_SSDP_ID "tr069_connectionrequest_ssdp"
#define FIREWALL_CONTROLLER  "/usr/lib/amx/modules/mod-fw-amx.so"

static amxb_bus_ctx_t* bus_ctx = NULL;
char ubus_sock_url[UBUS_SOCK_URL_MAX_LEN] = "ubus:/var/run/ubus.sock";
char ubus_sock_url_tmp[UBUS_SOCK_URL_MAX_LEN] = "ubus:/tmp/run/ubus/ubus.sock";
char ubus_backend_url[UBUS_BE_URL_MAX_LEN] = "/usr/bin/mods/amxb/mod-amxb-ubus.so";
static amxm_shared_object_t* fw_module = NULL;

static void load_fw_controller(void) {
	if(amxm_so_open(&fw_module, "fw", FIREWALL_CONTROLLER)) {
		printf("ERROR: Couldn't open fw controller (%s)", FIREWALL_CONTROLLER);
	}
	return;
}

int init_amx(void) {
	int r = -1;
	if(bus_ctx != NULL) {
		r = 0;
	} else {
		r = amxb_be_load(ubus_backend_url);
		if(r == 0) {
			r = amxb_connect(&bus_ctx, ubus_sock_url);
			if (r) {
				r = amxb_connect(&bus_ctx, ubus_sock_url_tmp);
			}
			load_fw_controller();
		}
	}
	return r;
}

void shutdown_amx(void) {
	amxb_disconnect(bus_ctx);
	if(fw_module) {
		amxm_so_close(&fw_module);
	}
	bus_ctx = NULL;
	return;
}

amxb_bus_ctx_t* get_amx_bus_ctx(void) {
	return bus_ctx;
}

int wait_amx_object(void) {
	int res = -1;
	res = amxb_wait_for_object("ManagementServer.");
	return res;
}

int get_amx(const char* name, amxc_var_t* ret) {
	int res = 0;
	when_failed(amxb_get(bus_ctx, name, 0, ret, 0), exit);
	if(amxc_var_type_of(ret) != AMXC_VAR_ID_NULL) {
		res = 1;
	}
exit:
	return res;
}

unsigned short get_amx_agent_protocol(void) {
	unsigned short protocol = 4;
	amxc_var_t ret;
	if (init_amx()) {
		return 0;
	}
	amxc_var_init(&ret);
	if (get_amx("ManagementServer.InternalSettings.", &ret)) {
		const char* ip = GETP_CHAR(&ret, "0.0.PreferredIPVersion");
		if (ip && strcmp(ip, "IPV6PREFERRED") == 0) {
			protocol = 6;
		}
	}
	amxc_var_clean(&ret);
	return protocol;
}

unsigned short get_amx_agent_port(void) {
	unsigned short port = 0;
	amxc_var_t ret;
	if (init_amx()) {
		return 0;
	}
	amxc_var_init(&ret);
	if (get_amx("ManagementServer.ConnRequest.", &ret)) {
		port = GETP_UINT32(&ret, "0.0.ConnRequestPort");
	}
	amxc_var_clean(&ret);
	return port;
}

char* get_amx_agent_url(void) {
	static char url[256] = {0};
	const char* purl = NULL;
	amxc_var_t ret;
	if (init_amx()) {
		return 0;
	}
	amxc_var_init(&ret);
	if (get_amx("ManagementServer.", &ret)) {
		purl = GETP_CHAR(&ret, "0.0.URL");
		if (purl && strlen(purl))
		strncpy(&url[0], purl, 255);
	}
	amxc_var_clean(&ret);
	return url;
}

char* get_amx_acs_ip(void) {
	static char acs_ip[256] = {0};
	const char* pacs_ip = NULL;
	amxc_var_t ret;
	if (init_amx()) {
		return 0;
	}
	amxc_var_init(&ret);
	if (get_amx("ManagementServer.State.", &ret)) {
		pacs_ip = GETP_CHAR(&ret, "0.0.ACSIP");
		if (pacs_ip && strlen(pacs_ip))
		strncpy(&acs_ip[0], pacs_ip, 255);
	}
	amxc_var_clean(&ret);
	return acs_ip;
}

bool isAddressIpV6(const char* address) {
	struct in6_addr result;
	if(!address) {
		return false;
	}
	if(inet_pton(AF_INET6, address, &result) == 1) {
		return true;
	}
	return false;
}

char* get_amx_agent_ip6(void) {
	static char ip6[256] = {0};
	amxc_var_t ret;
	if (init_amx()) {
		return 0;
	}
	amxc_var_init(&ret);
	if (get_amx("IP.Interface.lan.IPv6Address.[Alias != 'LLA' && Enable == 1 && IPAddress != '' && IPAddressStatus == 'Preferred'].", &ret)) {
		const char* ip = GETP_CHAR(&ret, "0.0.IPAddress");
		if (ip)
		strncpy(&ip6[0], ip, 255);
	}
	amxc_var_clean(&ret);
	return ip6;
}

int get_amx_agent_is_set_ip6(void) {
	int res = 0;
	amxc_var_t ret;
	if (init_amx()) {
		return 0;
	}
	amxc_var_init(&ret);
	if (get_amx("IP.Interface.lan.IPv6Address.[Alias != 'LLA' && Enable == 1 && IPAddress != '' && IPAddressStatus == 'Preferred'].", &ret)) {
		const char* ip = GETP_CHAR(&ret, "0.0.IPAddress");
		if (ip) res = 1;
	}
	amxc_var_clean(&ret);
	return res;
}

int get_amx_agent_is_set_ip4(void) {
	int res = 0;
	amxc_var_t ret;
	if (init_amx()) {
		return 0;
	}
	amxc_var_init(&ret);
	if (get_amx("IP.Interface.[Alias == 'lan'].IPv4Address.[Enable == 1].", &ret)) {
		const char* ip = GETP_CHAR(&ret, "0.0.IPAddress");
		if (ip) res = 1;
	}
	amxc_var_clean(&ret);
	return res;
}

void create_upnp_firewall_rule(const char* name, const char* proto, uint32_t port, int ip_ver) {
	amxc_var_t mgmt_server;
	const char* interface;

	amxc_var_t ret;
	amxc_var_t args;

	when_false(get_amx("ManagementServer.", &mgmt_server), exit);
	interface = GETP_CHAR(&mgmt_server, "0.Interface");

	amxc_var_init(&args);
	amxc_var_init(&ret);
	amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
	amxc_var_add_key(cstring_t, &args, "id", name);
	amxc_var_add_key(cstring_t, &args, "protocol", proto);
	amxc_var_add_key(cstring_t, &args, "interface", interface);
	amxc_var_add_key(uint32_t, &args, "destination_port", port);
	amxc_var_add_key(uint32_t, &args, "ipversion", ip_ver);
	amxc_var_add_key(bool, &args, "enable", true);
	amxm_execute_function("fw", "fw", "set_service", &args, &ret);
exit:
	amxc_var_clean(&ret);
	amxc_var_clean(&args);
	amxc_var_clean(&mgmt_server);
}

void destroy_upnp_firewall_rule(const char* id) {
	amxc_var_t ret;
	amxc_var_t args;

	amxc_var_init(&args);
	amxc_var_init(&ret);
	amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
	amxc_var_add_key(cstring_t, &args, "id", id);
	amxm_execute_function("fw", "fw", "delete_service", &args, &ret);
	amxc_var_clean(&args);
	amxc_var_clean(&ret);
}

void create_upnp_firewall_rules(unsigned short port, int isIPv6) {
	create_upnp_firewall_rule(FIREWALL_UPNP_ID, "6", port, 4);
	if (isIPv6){
		create_upnp_firewall_rule(FIREWALL_UPNP_ID "6", "6", port, 6);
	}
}

void create_upnp_ssdp_firewall_rules(int isIPv6) {
	create_upnp_firewall_rule(FIREWALL_UPNP_SSDP_ID, "17", 1900, 4);
	if (isIPv6){
		create_upnp_firewall_rule(FIREWALL_UPNP_SSDP_ID "6", "17", 1900, 6);
	}
}

void destroy_upnp_firewall_rules(int isIPv6) {
	destroy_upnp_firewall_rule(FIREWALL_UPNP_ID);
	if (isIPv6){
		destroy_upnp_firewall_rule(FIREWALL_UPNP_ID "6");
	}
}

void destroy_upnp_ssdp_firewall_rules(int isIPv6) {
	destroy_upnp_firewall_rule(FIREWALL_UPNP_SSDP_ID);
	if (isIPv6){
		destroy_upnp_firewall_rule(FIREWALL_UPNP_SSDP_ID "6");
	}
}

int call_amx_updateConnectionRequestURL(const char* host, const char* port) {
	int res = 1;
	amxc_var_t ret;
	amxc_var_t arg;
	if (init_amx()) {
		return 1;
	}
	amxc_var_init(&ret);
	amxc_var_init(&arg);
	amxc_var_set_type(&arg, AMXC_VAR_ID_HTABLE);
	when_null(amxc_var_add_key(cstring_t, &arg, "host",  host), exit);
	when_null(amxc_var_add_key(cstring_t, &arg, "port",  port), exit);
	when_null(amxc_var_add_key(bool, &arg, "update",  true), exit);
	when_failed(amxb_call(bus_ctx, "ManagementServer", "updateConnectionRequestURL", &arg, &ret, 1), exit);
	res = 0;
exit:
	amxc_var_clean(&ret);
	amxc_var_clean(&arg);
	return res;
}
