/*******************************************************************************
 *
 * Copyright (c) 2000-2003 Intel Corporation
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * - Redistributions of source code must retain the above copyright notice,
 * this list of conditions and the following disclaimer.
 * - Redistributions in binary form must reproduce the above copyright notice,
 * this list of conditions and the following disclaimer in the documentation
 * and/or other materials provided with the distribution.
 * - Neither name of Intel Corporation nor the names of its contributors
 * may be used to endorse or promote products derived from this software
 * without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL INTEL OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 * NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 ******************************************************************************/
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
#include <tr069-connectionrequest.h>
#include <amxmisc.h>
#include <sys/socket.h>

#define UPNP_PROTOCOL "TCP"

#define DEFAULT_TIMEOUT "300"
#define DEFAULT_MARK	0xffff

/*!
 * Mutex for protecting the global device list in a multi-threaded,
 * asynchronous environment. All functions should lock this mutex before
 * reading or writing the device list.
 */
ithread_mutex_t DeviceListMutex;

typedef void (*refresh_func_t)(int devnum);

typedef struct {
    int devnum;
    int active;
    refresh_func_t func;
    volatile int reset_counter;
} keepalive_entry;

static keepalive_entry timers[MAX_KEEPALIVE_THREADS];
static pthread_mutex_t timers_mutex = PTHREAD_MUTEX_INITIALIZER;

UpnpClient_Handle ctrlpt_handle = -1;

/*! Device type for device. */
const char DeviceType[] = "urn:schemas-upnp-org:device:InternetGatewayDevice:2";

/*! Service names.*/
const char *ServiceName[] = {
	"WANIPConnection",
	"WANPPPConnection",
	"WANIPv6FirewallControl"
};
const char *ServiceType[] = {
	"urn:schemas-upnp-org:service:WANIPConnection:2",
	"urn:schemas-upnp-org:service:WANPPPConnection:1",
	"urn:schemas-upnp-org:service:WANIPv6FirewallControl:1"
};

const char *VarName[][MAXVARS] = {
	{"PossibleConnectionTypes", "ConnectionStatus", "ExternalIPAddress",
		"PortMappingNumberOfEntries", "SystemUpdateID"},
	{"PossibleConnectionTypes", "ConnectionStatus", "ExternalIPAddress",
		"PortMappingNumberOfEntries", "SystemUpdateID"},
	{"PossibleConnectionTypes", "ConnectionStatus", "ExternalIPAddress",
		"PortMappingNumberOfEntries", "SystemUpdateID"}
};

const int supportIPv6[] = {0, 0, 1};
int VarCount[] = {5, 5, 5};

/*!
   Timeout to request during subscriptions
 */
int default_timeout = 1801;

char ListenPort[] = "50805";
char *ExternalPort = NULL;
char *LocalIp6 = NULL;
char *BootID = NULL;
unsigned short iExternalPort = 50805;
static int isIPv6Mode = 0;
static int GlobalDev = 0;
static int verbose = 0;

/*!
   The first node in the global device list, or NULL if empty
 */
struct DeviceNode *GlobalDeviceList = NULL;

int CtrlPointGetDevice(int devnum, struct DeviceNode **devnode);
int CtrlPointCallbackEventHandler(
	Upnp_EventType EventType, const void *Event, void *Cookie);
void AddAnyPortMapping(int devnum);
void AddPortMapping(int devnum);
void GetSpecificPortMappingEntry(int devnum);
void AddPinhole(int devnum);
void UpdatePinhole(int devnum);
static void *keepalive_thread(void *arg);
void start_keepalive_timer(int devnum, refresh_func_t func);

void UpdateRemotePort(const char *port) {
	if (ExternalPort) {
		if (strcmp(ExternalPort, port) != 0) {
			free(ExternalPort);
			ExternalPort = strdup(port);
		}
	} else {
		ExternalPort = strdup(port);
	}
	iExternalPort = atoi(ExternalPort);
}

void UpdateRemotePorti(unsigned short port) {
	char buf[6];
	iExternalPort = port;
	snprintf(buf, 6, "%hu", port);
	UpdateRemotePort(buf);
}

int updateUniqueID(int devnum, char* uniqueid) {
	struct DeviceNode *devnode;
	int rc = ERROR;
	rc = CtrlPointGetDevice(devnum & 0xff, &devnode);
	if (SUCCESS == rc) {
		char* puniqueid = 
			devnode->device.Service[devnum >> 8].VariableStrVal[2];
		if (puniqueid) {
			free(puniqueid);
		}
		devnode->device.Service[devnum >> 8].VariableStrVal[2] =
			strdup(uniqueid);
	}
	return rc;
}

int updateConnectionRequestURL(int devnum) {
	struct DeviceNode *devnode;
	char* ExternalHost = NULL;
	char buf[256] = {0};
	int rc = ERROR;
	if (devnum == DEFAULT_MARK) {
		ExternalHost = UpnpGetServerIpAddress();
		if (isIPv6Mode) {
			snprintf(buf, 255, "[%s]", UpnpGetServerIp6Address());
			ExternalHost = buf;
		}
		rc = SUCCESS;
	} else {
		rc = CtrlPointGetDevice(devnum & 0xff, &devnode);
		if (SUCCESS == rc) {
			ExternalHost =
				devnode->device.Service[devnum >> 8].VariableStrVal[2];
			if (isIPv6Mode) {
				snprintf(buf, 255, "[%s]", LocalIp6);
				ExternalHost = buf;
			}
		}
	}
	if (call_amx_updateConnectionRequestURL(ExternalHost, ExternalPort)) {
		Util_Print("updateConnectionRequestURL is failed\n");
	} else {
		Util_Print("updateConnectionRequestURL is OK {%s:%s}\n",
			ExternalHost, ExternalPort
		);
	}
	return rc;
}

/********************************************************************************
 * CtrlPointDeleteNode
 *
 * Description:
 *       Delete a device node from the global device list.  Note that this
 *       function is NOT thread safe, and should be called from another
 *       function that has already locked the global device list.
 *
 * Parameters:
 *   node -- The device node
 *
 ********************************************************************************/
int CtrlPointDeleteNode(struct DeviceNode *node)
{
	int rc, service, var;

	if (NULL == node) {
		Util_Print(
			"ERROR: CtrlPointDeleteNode: Node is empty\n");
		return ERROR;
	}

	for (service = 0; service < SERVICE_SERVCOUNT; service++) {
		/*
		   If we have a valid control SID, then unsubscribe
		 */
		if (strcmp(node->device.Service[service].SID, "") != 0) {
			rc = UpnpUnSubscribe(ctrlpt_handle,
				node->device.Service[service].SID);
			if (UPNP_E_SUCCESS == rc) {
				Util_Print("Unsubscribed from %s "
						 "EventURL with SID=%s\n",
					ServiceName[service],
					node->device.Service[service].SID);
			} else {
				Util_Print("Error unsubscribing to %s "
						 "EventURL -- %d\n",
					ServiceName[service],
					rc);
			}
		}

		for (var = 0; var < VarCount[service]; var++) {
			if (node->device.Service[service]
					.VariableStrVal[var]) {
				free(node->device.Service[service]
						.VariableStrVal[var]);
			}
		}
	}

	/*Notify New Device Added */
	Util_StateUpdate(NULL, NULL, node->device.UDN, DEVICE_REMOVED);
	free(node);
	node = NULL;

	return SUCCESS;
}

/********************************************************************************
 * CtrlPointRemoveDevice
 *
 * Description:
 *       Remove a device from the global device list.
 *
 * Parameters:
 *   UDN -- The Unique Device Name for the device to remove
 *
 ********************************************************************************/
int CtrlPointRemoveDevice(const char *UDN)
{
	struct DeviceNode *curdevnode;
	struct DeviceNode *prevdevnode;

	ithread_mutex_lock(&DeviceListMutex);

	curdevnode = GlobalDeviceList;
	if (!curdevnode) {
		Util_Print("WARNING: CtrlPointRemoveDevice: Device "
				 "list empty\n");
	} else {
		if (0 == strcmp(curdevnode->device.UDN, UDN)) {
			GlobalDeviceList = curdevnode->next;
			CtrlPointDeleteNode(curdevnode);
		} else {
			prevdevnode = curdevnode;
			curdevnode = curdevnode->next;
			while (curdevnode) {
				if (strcmp(curdevnode->device.UDN, UDN) == 0) {
					prevdevnode->next = curdevnode->next;
					CtrlPointDeleteNode(curdevnode);
					break;
				}
				prevdevnode = curdevnode;
				curdevnode = curdevnode->next;
			}
		}
	}

	ithread_mutex_unlock(&DeviceListMutex);

	return SUCCESS;
}

/********************************************************************************
 * CtrlPointRemoveAll
 *
 * Description:
 *       Remove all devices from the global device list.
 *
 * Parameters:
 *   None
 *
 ********************************************************************************/
int CtrlPointRemoveAll(void)
{
	struct DeviceNode *curdevnode, *next;

	ithread_mutex_lock(&DeviceListMutex);

	curdevnode = GlobalDeviceList;
	GlobalDeviceList = NULL;

	while (curdevnode) {
		next = curdevnode->next;
		CtrlPointDeleteNode(curdevnode);
		curdevnode = next;
	}

	ithread_mutex_unlock(&DeviceListMutex);

	return SUCCESS;
}

/********************************************************************************
 * CtrlPointRefresh
 *
 * Description:
 *       Clear the current global device list and issue new search
 *	 requests to build it up again from scratch.
 *
 * Parameters:
 *   None
 *
 ********************************************************************************/
int CtrlPointRefresh(void)
{
	int rc;

	CtrlPointRemoveAll();
	/* Search for all devices of type device version 1,
	 * waiting for up to 5 seconds for the response */
	rc = UpnpSearchAsync(ctrlpt_handle, 5, DeviceType, NULL);
	if (UPNP_E_SUCCESS != rc) {
		Util_Print("Error sending search request%d\n", rc);

		return ERROR;
	}

	return SUCCESS;
}

/********************************************************************************
 * CtrlPointSendAction
 *
 * Description:
 *       Send an Action request to the specified service of a device.
 *
 * Parameters:
 *   service -- The service
 *   devnum -- The number of the device (order in the list,
 *             starting with 1)
 *   actionname -- The name of the action.
 *   param_name -- An array of parameter names
 *   param_val -- The corresponding parameter values
 *   param_count -- The number of parameters
 *
 ********************************************************************************/
int CtrlPointSendAction(int service,
	int devnum,
	const char *actionname,
	const char **param_name,
	char **param_val,
	int param_count)
{
	struct DeviceNode *devnode;
	IXML_Document *actionNode = NULL;
	int rc = SUCCESS;
	int param;

	ithread_mutex_lock(&DeviceListMutex);

	rc = CtrlPointGetDevice(devnum, &devnode);
	if (SUCCESS == rc) {
		if (0 == param_count) {
			actionNode = UpnpMakeAction(
				actionname, ServiceType[service], 0, NULL);
		} else {
			for (param = 0; param < param_count; param++) {
				if (UpnpAddToAction(&actionNode,
						actionname,
						ServiceType[service],
						param_name[param],
						((param == 0) && (param_val[param] == NULL)) ?
						devnode->device.Service[service].VariableStrVal[2] :
						param_val[param]) !=
					UPNP_E_SUCCESS) {
					Util_Print(
						"ERROR: CtrlPointSendAction: "
						"Trying to add action param\n");
					/*return -1; // TBD - BAD! leaves mutex
					 * locked */
				}
			}
		}

		GlobalDev = (devnum | (service << 8));
		rc = UpnpSendActionAsync(ctrlpt_handle,
			devnode->device.Service[service].ControlURL,
			ServiceType[service],
			NULL,
			actionNode,
			CtrlPointCallbackEventHandler,
			NULL);

		if (rc != UPNP_E_SUCCESS) {
			Util_Print(
				"Error in UpnpSendActionAsync -- %d\n", rc);
			rc = ERROR;
		}
	}

	ithread_mutex_unlock(&DeviceListMutex);

	if (actionNode)
		ixmlDocument_free(actionNode);

	return rc;
}

/********************************************************************************
 * CtrlPointGetDevice
 *
 * Description:
 *       Given a list number, returns the pointer to the device
 *       node at that position in the global device list.  Note
 *       that this function is not thread safe.  It must be called
 *       from a function that has locked the global device list.
 *
 * Parameters:
 *   devnum -- The number of the device (order in the list,
 *             starting with 1)
 *   devnode -- The output device node pointer
 *
 ********************************************************************************/
int CtrlPointGetDevice(int devnum, struct DeviceNode **devnode)
{
	int count = devnum;
	struct DeviceNode *tmpdevnode = NULL;

	if (count)
		tmpdevnode = GlobalDeviceList;
	while (--count && tmpdevnode) {
		tmpdevnode = tmpdevnode->next;
	}
	if (!tmpdevnode) {
		Util_Print(
			"Error finding Device number -- %d\n", devnum);
		return ERROR;
	}
	*devnode = tmpdevnode;

	return SUCCESS;
}

/********************************************************************************
 * CtrlPointPrintList
 *
 * Description:
 *       Print the universal device names for each device in the global device
 *list
 *
 * Parameters:
 *   None
 *
 ********************************************************************************/
int CtrlPointPrintList()
{
	struct DeviceNode *tmpdevnode;
	int i = 0;

	ithread_mutex_lock(&DeviceListMutex);

	Util_Print("CtrlPointPrintList:\n");
	tmpdevnode = GlobalDeviceList;
	while (tmpdevnode) {
		Util_Print(" %3d -- %s\n", ++i, tmpdevnode->device.UDN);
		tmpdevnode = tmpdevnode->next;
	}
	Util_Print("\n");
	ithread_mutex_unlock(&DeviceListMutex);

	return SUCCESS;
}

/********************************************************************************
 * CtrlPointPrintDevice
 *
 * Description:
 *       Print the identifiers and state table for a device from
 *       the global device list.
 *
 * Parameters:
 *   devnum -- The number of the device (order in the list,
 *             starting with 1)
 *
 ********************************************************************************/
int CtrlPointPrintDevice(int devnum)
{
	struct DeviceNode *tmpdevnode;
	int i = 0, service, var;
	char spacer[15];

	if (devnum <= 0) {
		Util_Print("Error in CtrlPointPrintDevice: "
				 "invalid devnum = %d\n",
			devnum);
		return ERROR;
	}

	ithread_mutex_lock(&DeviceListMutex);

	Util_Print("CtrlPointPrintDevice:\n");
	tmpdevnode = GlobalDeviceList;
	while (tmpdevnode) {
		i++;
		if (i == devnum)
			break;
		tmpdevnode = tmpdevnode->next;
	}
	if (!tmpdevnode) {
		Util_Print(
			"Error in CtrlPointPrintDevice: "
			"invalid devnum = %d  --  actual device count = %d\n",
			devnum,
			i);
	} else {
		Util_Print("  Device -- %d\n"
				 "    |                  \n"
				 "    +- UDN        = %s\n"
				 "    +- DescDocURL     = %s\n"
				 "    +- FriendlyName   = %s\n"
				 "    +- PresURL        = %s\n"
				 "    +- Adver. TimeOut = %d\n",
			devnum,
			tmpdevnode->device.UDN,
			tmpdevnode->device.DescDocURL,
			tmpdevnode->device.FriendlyName,
			tmpdevnode->device.PresURL,
			tmpdevnode->device.AdvrTimeOut);
		for (service = 0; service < SERVICE_SERVCOUNT; service++) {
			if (service < SERVICE_SERVCOUNT - 1)
				sprintf(spacer, "    |    ");
			else
				sprintf(spacer, "         ");
			Util_Print("    |                  \n"
					 "    +- %s Service\n"
					 "%s+- ServiceId       = %s\n"
					 "%s+- ServiceType     = %s\n"
					 "%s+- EventURL        = %s\n"
					 "%s+- ControlURL      = %s\n"
					 "%s+- SID             = %s\n"
					 "%s+- ServiceStateTable\n",
				ServiceName[service],
				spacer,
				tmpdevnode->device.Service[service].ServiceId,
				spacer,
				tmpdevnode->device.Service[service]
					.ServiceType,
				spacer,
				tmpdevnode->device.Service[service].EventURL,
				spacer,
				tmpdevnode->device.Service[service]
					.ControlURL,
				spacer,
				tmpdevnode->device.Service[service].SID,
				spacer);
			for (var = 0; var < VarCount[service]; var++) {
				Util_Print("%s     +- %-10s = %s\n",
					spacer,
					VarName[service][var],
					tmpdevnode->device.Service[service]
						.VariableStrVal[var]);
			}
		}
	}
	Util_Print("\n");
	ithread_mutex_unlock(&DeviceListMutex);

	return SUCCESS;
}

/********************************************************************************
 * CtrlPointAddDevice
 *
 * Description:
 *       If the device is not already included in the global device list,
 *       add it.  Otherwise, update its advertisement expiration timeout.
 *
 * Parameters:
 *   DescDoc -- The description document for the device
 *   location -- The location of the description document URL
 *   expires -- The expiration time for this advertisement
 *
 ********************************************************************************/
int CtrlPointAddDevice(
	IXML_Document *DescDoc, const char *location, int expires)
{
	char *deviceType = NULL;
	char *friendlyName = NULL;
	char *presURL = NULL;
	char *relURL = NULL;
	char *UDN = NULL;
	char *serviceId[SERVICE_SERVCOUNT] = {NULL};
	char *eventURL[SERVICE_SERVCOUNT] = {NULL};
	char *controlURL[SERVICE_SERVCOUNT] = {NULL};
	Upnp_SID eventSID[SERVICE_SERVCOUNT];
	int TimeOut[SERVICE_SERVCOUNT];
	struct DeviceNode *deviceNode;
	struct DeviceNode *tmpdevnode;
	int ret = 1;
	int found = 0;
	int service;
	int var;
	struct 
	{
		IXML_NodeList *deviceList1;
		IXML_NodeList *device1;
		IXML_NodeList *deviceList2;
		IXML_NodeList *device2;
	} treeServ = {NULL, NULL, NULL, NULL};
	IXML_Document myDoc;

	TimeOut[0] = default_timeout;
	TimeOut[1] = default_timeout;
	ithread_mutex_lock(&DeviceListMutex);

	/* Read key elements from description document */
	UDN = Util_GetFirstDocumentItem(DescDoc, "UDN");
	deviceType = Util_GetFirstDocumentItem(DescDoc, "deviceType");
	friendlyName = Util_GetFirstDocumentItem(DescDoc, "friendlyName");
	relURL = Util_GetFirstDocumentItem(DescDoc, "presentationURL");

	treeServ.deviceList1 = ixmlDocument_getElementsByTagName(DescDoc,
		"deviceList");
	treeServ.device1 = ixmlElement_getElementsByTagName(
		(IXML_Element *)ixmlNodeList_item(treeServ.deviceList1, 0), "device");
	treeServ.deviceList2 = ixmlElement_getElementsByTagName(
		(IXML_Element *)ixmlNodeList_item(treeServ.device1, 0), "deviceList");
	treeServ.device2 = ixmlElement_getElementsByTagName(
		(IXML_Element *)ixmlNodeList_item(treeServ.deviceList2, 0), "device");

	myDoc.n = *treeServ.device2->nodeItem;

	ret = UpnpResolveURL2(location, relURL, &presURL);

	if (UPNP_E_SUCCESS != ret)
		Util_Print("Error generating presURL from %s\n",
			relURL);

	if (strcmp(deviceType, DeviceType) == 0) {

		/* Check if this device is already in the list */
		tmpdevnode = GlobalDeviceList;
		while (tmpdevnode) {
			if (strcmp(tmpdevnode->device.UDN, UDN) == 0) {
				found = 1;
				break;
			}
			tmpdevnode = tmpdevnode->next;
		}

		if (found) {
			/* The device is already there, so just update  */
			/* the advertisement timeout field */
			tmpdevnode->device.AdvrTimeOut = expires;
		} else {
			for (service = 0; service < SERVICE_SERVCOUNT;
				service++) {
				if ((isIPv6Mode == supportIPv6[service]) &&
					Util_FindAndParseService(&myDoc,
						location,
						ServiceType[service],
						&serviceId[service],
						&eventURL[service],
						&controlURL[service])) {
					Util_Print("Subscribing to "
							 "EventURL %s...\n",
						eventURL[service]);
					ret = UpnpSubscribe(ctrlpt_handle,
						eventURL[service],
						&TimeOut[service],
						eventSID[service]);
					if (ret == UPNP_E_SUCCESS) {
						Util_Print(
							"Subscribed to "
							"EventURL with "
							"SID=%s\n",
							eventSID[service]);
					} else {
						Util_Print(
							"Error Subscribing to "
							"EventURL -- %d\n",
							ret);
						strcpy(eventSID[service], "");
					}
				}
			}
			/* Create a new device node */
			deviceNode = (struct DeviceNode *)malloc(
				sizeof(struct DeviceNode));
			strcpy(deviceNode->device.UDN, UDN);
			strcpy(deviceNode->device.DescDocURL, location);
			strcpy(deviceNode->device.FriendlyName, friendlyName);
			strcpy(deviceNode->device.PresURL, presURL);
			deviceNode->device.AdvrTimeOut = expires;
			for (service = 0; service < SERVICE_SERVCOUNT;
				service++) {
				if (serviceId[service] == NULL) {
					/* not found */
					continue;
				}
				strcpy(deviceNode->device.Service[service]
						.ServiceId,
					serviceId[service]);
				strcpy(deviceNode->device.Service[service]
						.ServiceType,
					ServiceType[service]);
				strcpy(deviceNode->device.Service[service]
						.ControlURL,
					controlURL[service]);
				strcpy(deviceNode->device.Service[service]
						.EventURL,
					eventURL[service]);
				strcpy(deviceNode->device.Service[service]
						.SID,
					eventSID[service]);
				for (var = 0; var < VarCount[service];
					var++) {
					deviceNode->device.Service[service]
						.VariableStrVal[var] =
						(char *)malloc(MAX_VAL_LEN);
					strcpy(deviceNode->device
							.Service[service]
							.VariableStrVal[var],
						"");
				}
			}
			deviceNode->next = NULL;
			/* Insert the new device node in the list */
			if ((tmpdevnode = GlobalDeviceList)) {
				while (tmpdevnode) {
					if (tmpdevnode->next) {
						tmpdevnode = tmpdevnode->next;
					} else {
						tmpdevnode->next = deviceNode;
						break;
					}
				}
			} else {
				GlobalDeviceList = deviceNode;
			}
			/*Notify New Device Added */
			Util_StateUpdate(NULL,
				NULL,
				deviceNode->device.UDN,
				DEVICE_ADDED);
		}
	}

	ithread_mutex_unlock(&DeviceListMutex);

	if (deviceType)
		free(deviceType);
	if (friendlyName)
		free(friendlyName);
	if (UDN)
		free(UDN);
	if (relURL)
		free(relURL);
	if (presURL)
		free(presURL);
	for (service = 0; service < SERVICE_SERVCOUNT; service++) {
		if (serviceId[service])
			free(serviceId[service]);
		if (controlURL[service])
			free(controlURL[service]);
		if (eventURL[service])
			free(eventURL[service]);
	}

	return found;
}

void StateUpdate(
	char *UDN, int Service, IXML_Document *ChangedVariables, char **State)
{
	IXML_NodeList *properties;
	IXML_NodeList *variables;
	IXML_Element *property;
	IXML_Element *variable;
	long unsigned int length;
	long unsigned int length1;
	long unsigned int i;
	int j;
	char *tmpstate = NULL;
	(void)UDN;

	Util_Print("State Update (service %d):\n", Service);
	/* Find all of the e:property tags in the document */
	properties = ixmlDocument_getElementsByTagName(
		ChangedVariables, "e:property");
	if (properties) {
		length = ixmlNodeList_length(properties);
		for (i = 0; i < length; i++) {
			/* Loop through each property change found */
			property = (IXML_Element *)ixmlNodeList_item(
				properties, i);
			/* For each variable name in the state table,
			 * check if this is a corresponding property change */
			for (j = 0; j < VarCount[Service]; j++) {
				variables = ixmlElement_getElementsByTagName(
					property, VarName[Service][j]);
				/* If a match is found, extract
				 * the value, and update the state table */
				if (variables) {
					length1 =
						ixmlNodeList_length(variables);
					if (length1) {
						variable = (IXML_Element *)
							ixmlNodeList_item(
								variables, 0);
						tmpstate =
							Util_GetElementValue(
								variable);
						if (tmpstate) {
							strcpy(State[j],
								tmpstate);
							Util_Print(
								" Variable "
								"Name: %s New "
								"Value:'%s'\n",
								VarName
									[Service]
									[j],
								State[j]);
						}
						if (tmpstate)
							free(tmpstate);
						tmpstate = NULL;
					}
					ixmlNodeList_free(variables);
					variables = NULL;
				}
			}
		}
		ixmlNodeList_free(properties);
	}
	return;
}

/********************************************************************************
 * CtrlPointHandleEvent
 *
 * Description:
 *       Handle a UPnP event that was received.  Process the event and update
 *       the appropriate service state table.
 *
 * Parameters:
 *   sid -- The subscription id for the event
 *   eventkey -- The eventkey number for the event
 *   changes -- The DOM document representing the changes
 *
 ********************************************************************************/
void CtrlPointHandleEvent(
	const char *sid, int evntkey, IXML_Document *changes)
{
	struct DeviceNode *tmpdevnode;
	int service;
	int count = 1;

	ithread_mutex_lock(&DeviceListMutex);

	tmpdevnode = GlobalDeviceList;
	while (tmpdevnode) {
		for (service = 0; service < SERVICE_SERVCOUNT; ++service) {
			if (strcmp(tmpdevnode->device.Service[service].SID,
					sid) == 0) {
				Util_Print(
					"Received %s Event: %d for SID %s\n",
					ServiceName[service],
					evntkey,
					sid);
				StateUpdate(tmpdevnode->device.UDN,
					service,
					changes,
					(char **)&tmpdevnode->device
						.Service[service]
						.VariableStrVal);
				tmpdevnode->device
					.Service[service]
					.Active = 1;
				break;
			}
		}
		tmpdevnode = tmpdevnode->next;
	}

	ithread_mutex_unlock(&DeviceListMutex);

	tmpdevnode = GlobalDeviceList;
	while (tmpdevnode) {
		for (service = 0; service < SERVICE_SERVCOUNT; ++service) {
			if (tmpdevnode->device.Service[service].Active) {
				Util_Print("Active service %d devnum %d\n", service, count);
				switch (service) {
					case 0:
						if (isIPv6Mode == 0) {
							Util_Print("AddAnyPortMapping IPv(%d)\n",
								isIPv6Mode ? 6 : 4);
							AddAnyPortMapping(count);
							start_keepalive_timer(count, AddAnyPortMapping);
						}
					break;
					case 1:
						if (isIPv6Mode == 0) {
							Util_Print("GetSpecificPortMappingEntry IPv(%d)\n",
								isIPv6Mode ? 6 : 4);
							GetSpecificPortMappingEntry(count);
						}
					break;
					case 2:
						if (isIPv6Mode) {
							Util_Print("AddPinhole IPv(%d)\n",
								isIPv6Mode ? 6 : 4);
							UpdateRemotePorti(iExternalPort);
							AddPinhole(count);
							start_keepalive_timer(count, UpdatePinhole);
						}
					break;
				}
				tmpdevnode->device.Service[service].Active = 0;
			}
		}
		tmpdevnode = tmpdevnode->next;
		count++;
	}
}

/********************************************************************************
 * CtrlPointHandleSubscribeUpdate
 *
 * Description:
 *       Handle a UPnP subscription update that was received.  Find the
 *       service the update belongs to, and update its subscription
 *       timeout.
 *
 * Parameters:
 *   eventURL -- The event URL for the subscription
 *   sid -- The subscription id for the subscription
 *   timeout  -- The new timeout for the subscription
 *
 ********************************************************************************/
void CtrlPointHandleSubscribeUpdate(
	const char *eventURL, const Upnp_SID sid, int timeout)
{
	struct DeviceNode *tmpdevnode;
	int service;
	(void)timeout;

	ithread_mutex_lock(&DeviceListMutex);

	tmpdevnode = GlobalDeviceList;
	while (tmpdevnode) {
		for (service = 0; service < SERVICE_SERVCOUNT; service++) {
			if (strcmp(tmpdevnode->device.Service[service]
					    .EventURL,
				    eventURL) == 0) {
				Util_Print("Received %s Event Renewal "
						 "for eventURL %s\n",
					ServiceName[service],
					eventURL);
				strcpy(tmpdevnode->device.Service[service]
						.SID,
					sid);
				break;
			}
		}

		tmpdevnode = tmpdevnode->next;
	}

	ithread_mutex_unlock(&DeviceListMutex);

	return;
}

/********************************************************************************
 * CtrlPointCallbackEventHandler
 *
 * Description:
 *       The callback handler registered with the SDK while registering
 *       the control point.  Detects the type of callback, and passes the
 *       request on to the appropriate function.
 *
 * Parameters:
 *   EventType -- The type of callback event
 *   Event -- Data structure containing event data
 *   Cookie -- Optional data specified during callback registration
 *
 ********************************************************************************/
int CtrlPointCallbackEventHandler(
	Upnp_EventType EventType, const void *Event, void *Cookie)
{
	int errCode = 0;
	(void)Cookie;

	if (verbose)
		Util_PrintEvent(EventType, Event);
	switch (EventType) {
	/* SSDP Stuff */
	case UPNP_DISCOVERY_ADVERTISEMENT_ALIVE:
	case UPNP_DISCOVERY_SEARCH_RESULT: {
		const UpnpDiscovery *d_event = (UpnpDiscovery *)Event;
		IXML_Document *DescDoc = NULL;
		const char *location = NULL;
		const struct sockaddr_storage * destAddr = NULL;
		int errCode = UpnpDiscovery_get_ErrCode(d_event);

		if (errCode != UPNP_E_SUCCESS) {
			Util_Print(
				"Error in Discovery Callback -- %d\n", errCode);
			break;
		}

		if (BootID && strcmp(BootID, UpnpString_get_String(
			UpnpDiscovery_get_BootID(d_event))) != 0) {
			const char* deviceid = UpnpDiscovery_get_DeviceID_cstr(d_event);
			Util_Print("Remove '%s'\n",deviceid);
			CtrlPointRemoveDevice(deviceid);
			updateConnectionRequestURL(DEFAULT_MARK);
			free(BootID);
		}

		location = UpnpDiscovery_get_Location_cstr(d_event);
		if (UpnpDiscovery_get_ServiceType_cstr(d_event)) {
			const char* servicetype = UpnpDiscovery_get_ServiceType_cstr(d_event);
			int service;
			int isfound = 0;
			for (service = 0; service < SERVICE_SERVCOUNT; service++) {
				isfound |= (isIPv6Mode == supportIPv6[service]) &&
					!strcmp(servicetype, ServiceType[service]);
			}
			if (!isfound) {
				break;
			}
		}

		destAddr = UpnpDiscovery_get_DestAddr(d_event);
		if (destAddr) {
			if (isIPv6Mode) {
				if (destAddr->ss_family == (sa_family_t)AF_INET) {
					Util_Print("Incomming IPv4, but active IPv6\n");
					break;
				}
			} else {
				if (destAddr->ss_family == (sa_family_t)AF_INET6) {
					Util_Print("Incomming IPv6, but active IPv4\n");
					break;
				}
			}
		}

		errCode = UpnpDownloadXmlDoc(location, &DescDoc);
		if (errCode != UPNP_E_SUCCESS) {
			Util_Print("Error obtaining device description "
					 "from %s -- error = %d\n",
				location,
				errCode);
		} else {
			if (0 == CtrlPointAddDevice(DescDoc,
				location,
				UpnpDiscovery_get_Expires(d_event))) {
				if (BootID) {
					free(BootID);
				}
				BootID = strdup(UpnpString_get_String(
					UpnpDiscovery_get_BootID(d_event)));
				Util_Print("Detect BootID '%s' (%ld)\n", BootID,
					UpnpDiscovery_get_BootID_Length(d_event));
				CtrlPointPrintList();
			}
		}
		if (DescDoc) {
			ixmlDocument_free(DescDoc);
		}
		break;
	}
	case UPNP_DISCOVERY_SEARCH_TIMEOUT:
		/* Nothing to do here... */
		break;
	case UPNP_DISCOVERY_ADVERTISEMENT_BYEBYE: {
		UpnpDiscovery *d_event = (UpnpDiscovery *)Event;
		int errCode = UpnpDiscovery_get_ErrCode(d_event);
		const char *deviceId = UpnpString_get_String(
			UpnpDiscovery_get_DeviceID(d_event));

		if (errCode != UPNP_E_SUCCESS) {
			Util_Print(
				"Error in Discovery ByeBye Callback -- %d\n",
				errCode);
		}
		Util_Print("Received ByeBye for Device: %s\n", deviceId);
		CtrlPointRemoveDevice(deviceId);
		Util_Print("After byebye:\n");
		CtrlPointPrintList();
		break;
	}
	/* SOAP Stuff */
	case UPNP_CONTROL_ACTION_COMPLETE: {
		UpnpActionComplete *a_event = (UpnpActionComplete *)Event;
		int errCode = UpnpActionComplete_get_ErrCode(a_event);
		int devnum = GlobalDev;
		if (errCode != UPNP_E_SUCCESS) {
			if (errCode == 714) {
				if (1 == (devnum >> 8)) {
					AddPortMapping(devnum & 0xff);
					start_keepalive_timer(devnum & 0xff, AddPortMapping);
				}
			} else 
				Util_Print(
					"Error in  Action Complete Callback -- %d\n",
					errCode);
		} else {
			IXML_Document *actionResult =
			UpnpActionComplete_get_ActionResult(a_event);
			if (actionResult && devnum) {
				if (0 == (devnum >> 8)) {
					IXML_NodeList *NewReservedPort =
						ixmlDocument_getElementsByTagName(actionResult,
							"NewReservedPort");
					if (NewReservedPort) {
						IXML_Element *port =
						(IXML_Element *)ixmlNodeList_item(NewReservedPort, 0);
						char *localExternalPort = Util_GetElementValue(port);
						if (localExternalPort) {
							UpdateRemotePort(localExternalPort);
							updateConnectionRequestURL(devnum);
							free(localExternalPort);
						}
						ixmlNodeList_free(NewReservedPort);
					} 
				}
				if (1 == (devnum >> 8)) {
					IXML_NodeList *NewInternalClient =
						ixmlDocument_getElementsByTagName(actionResult,
						"NewInternalClient");
					if (NewInternalClient) {
						IXML_Element *client =
						(IXML_Element *)ixmlNodeList_item(NewInternalClient, 0);
						char *localclient = Util_GetElementValue(client);
						if (localclient) {
							if (strcmp(localclient,
								(char *)UpnpGetServerIpAddress()) == 0) {
								IXML_NodeList *NewInternalPort =
								ixmlDocument_getElementsByTagName(actionResult,
									"NewInternalPort");
								if (NewInternalPort) {
									IXML_Element *port =
									(IXML_Element *)ixmlNodeList_item(
										NewInternalPort, 0);
									char *localNewInternalPort =
									Util_GetElementValue(port);
									if (localNewInternalPort) {
										if (atoi(localNewInternalPort) == 
										iExternalPort) {
											UpdateRemotePorti(iExternalPort);
											updateConnectionRequestURL(devnum);
											AddPortMapping(devnum & 0xff);
											start_keepalive_timer(devnum & 0xff, AddPortMapping);
										} else {
											iExternalPort++;
											if (iExternalPort == 65535)
												iExternalPort = 1024;
											GetSpecificPortMappingEntry(devnum &
												0xff);
										}
										free(localNewInternalPort);
									}
									ixmlNodeList_free(NewInternalPort);
								}
							} else {
								iExternalPort++;
								if (iExternalPort == 65535) iExternalPort = 1024;
								GetSpecificPortMappingEntry(devnum & 0xff);
							}
							free(localclient);
						}
						ixmlNodeList_free(NewInternalClient);
					}
				}
				if (2 == (devnum >> 8)) {
					Util_Print("IPv6\n");
					IXML_NodeList *UniqueID =
					ixmlDocument_getElementsByTagName(actionResult, "UniqueID");
					if (UniqueID) {
						IXML_Element *id =
						(IXML_Element *)ixmlNodeList_item(UniqueID, 0);
						char *localExternalID = Util_GetElementValue(id);
						if (localExternalID) {
							UpdateRemotePorti(iExternalPort);
							updateConnectionRequestURL(devnum);
							updateUniqueID(devnum, localExternalID);
							UpdatePinhole(devnum & 0xff);
							free(localExternalID);
						}
						ixmlNodeList_free(UniqueID);
					}
				}
			}
		}

		GlobalDev = 0;
		break;
	}
	/* GENA Stuff */
	case UPNP_EVENT_RECEIVED: {
		UpnpEvent *e_event = (UpnpEvent *)Event;
		CtrlPointHandleEvent(UpnpEvent_get_SID_cstr(e_event),
			UpnpEvent_get_EventKey(e_event),
			UpnpEvent_get_ChangedVariables(e_event));
		break;
	}
	case UPNP_EVENT_SUBSCRIBE_COMPLETE:
	case UPNP_EVENT_UNSUBSCRIBE_COMPLETE:
	case UPNP_EVENT_RENEWAL_COMPLETE: {
		UpnpEventSubscribe *es_event = (UpnpEventSubscribe *)Event;

		errCode = UpnpEventSubscribe_get_ErrCode(es_event);
		if (errCode != UPNP_E_SUCCESS) {
			Util_Print(
				"Error in Event Subscribe Callback -- %d\n",
				errCode);
		} else {
			CtrlPointHandleSubscribeUpdate(
				UpnpString_get_String(
					UpnpEventSubscribe_get_PublisherUrl(
						es_event)),
				UpnpString_get_String(
					UpnpEventSubscribe_get_SID(es_event)),
				UpnpEventSubscribe_get_TimeOut(es_event));
		}
		break;
	}
	case UPNP_EVENT_AUTORENEWAL_FAILED:
	case UPNP_EVENT_SUBSCRIPTION_EXPIRED: {
		UpnpEventSubscribe *es_event = (UpnpEventSubscribe *)Event;
		int TimeOut = default_timeout;
		Upnp_SID newSID;

		errCode = UpnpSubscribe(ctrlpt_handle,
			UpnpString_get_String(
				UpnpEventSubscribe_get_PublisherUrl(es_event)),
			&TimeOut,
			newSID);
		if (errCode == UPNP_E_SUCCESS) {
			Util_Print(
				"Subscribed to EventURL with SID=%s\n", newSID);
			CtrlPointHandleSubscribeUpdate(
				UpnpString_get_String(
					UpnpEventSubscribe_get_PublisherUrl(
						es_event)),
				newSID,
				TimeOut);
		} else {
			Util_Print(
				"Error Subscribing to EventURL -- %d\n",
				errCode);
		}
		break;
	}
	/* ignore these cases, since this is not a device */
	case UPNP_EVENT_SUBSCRIPTION_REQUEST:
	case UPNP_CONTROL_GET_VAR_REQUEST:
	case UPNP_CONTROL_ACTION_REQUEST:
	case UPNP_CONTROL_GET_VAR_COMPLETE:
		break;
	}

	return 0;
}

void CtrlPointVerifyTimeouts(int incr)
{
	struct DeviceNode *prevdevnode;
	struct DeviceNode *curdevnode;
	int ret;

	ithread_mutex_lock(&DeviceListMutex);

	prevdevnode = NULL;
	curdevnode = GlobalDeviceList;
	while (curdevnode) {
		curdevnode->device.AdvrTimeOut -= incr;
		/*Util_Print("Advertisement Timeout: %d\n",
		 * curdevnode->device.AdvrTimeOut); */
		if (curdevnode->device.AdvrTimeOut <= 0) {
			/* This advertisement has expired, so we should remove
			 * the device from the list */
			if (GlobalDeviceList == curdevnode)
				GlobalDeviceList = curdevnode->next;
			else
				prevdevnode->next = curdevnode->next;
			CtrlPointDeleteNode(curdevnode);
			if (prevdevnode)
				curdevnode = prevdevnode->next;
			else
				curdevnode = GlobalDeviceList;
		} else {
			if (curdevnode->device.AdvrTimeOut < 2 * incr) {
				/* This advertisement is about to expire, so
				 * send out a search request for this device
				 * UDN to try to renew */
				ret = UpnpSearchAsync(ctrlpt_handle,
					incr,
					curdevnode->device.UDN,
					NULL);
				if (ret != UPNP_E_SUCCESS)
					Util_Print(
						"Error sending search request "
						"for Device UDN: %s -- err = "
						"%d\n",
						curdevnode->device.UDN,
						ret);
			}
			prevdevnode = curdevnode;
			curdevnode = curdevnode->next;
		}
	}

	ithread_mutex_unlock(&DeviceListMutex);
}

/*!
 * \brief Function that runs in its own thread and monitors advertisement
 * and subscription timeouts for devices in the global device list.
 */
static int CtrlPointTimerLoopRun = 1;
void *CtrlPointTimerLoop(void *args)
{
	/* how often to verify the timeouts, in seconds */
	int incr = 30;
	(void)args;

	while (CtrlPointTimerLoopRun) {
		isleep((unsigned int)incr);
		CtrlPointVerifyTimeouts(incr);
	}

	return NULL;
}

/*!
 * \brief Call this function to initialize the UPnP library and start the TV
 * Control Point.  This function creates a timer thread and provides a
 * callback handler to process any UPnP events that are received.
 *
 * \return SUCCESS if everything went well, else ERROR.
 */
int CtrlPointStart(char *iface,
	state_update updateFunctionPtr,
	int combo)
{
	ithread_t timer_thread;
	int rc;
	unsigned short port = 0;

	Util_RegisterUpdateFunction(updateFunctionPtr);

	ithread_mutex_init(&DeviceListMutex, 0);

	Util_Print("Initializing UPnP Sdk with\n"
			 "\tinterface = %s port = %u\n",
		iface ? iface : "{NULL}",
		port);

	rc = UpnpInit2(iface, port);
	if (rc != UPNP_E_SUCCESS) {
		Util_Print("UpnpInit2() Error: %d\n", rc);
		if (!combo) {
			UpnpFinish();
		}
		return ERROR;
	}

	Util_Print("UPnP Initialized\n"
			 "\tipv4 address = %s port = %u\n"
			 "\tipv6 address = %s port = %u\n"
			 "\tipv6ulagua address = %s port = %u\n",
		UpnpGetServerIpAddress(), UpnpGetServerPort(),
		UpnpGetServerIp6Address(), UpnpGetServerPort6(),
		UpnpGetServerUlaGuaIp6Address(), UpnpGetServerUlaGuaPort6());

        create_upnp_firewall_rules(UpnpGetServerPort(), isIPv6Mode);
        create_upnp_ssdp_firewall_rules(isIPv6Mode);

	Util_Print("Registering Control Point\n");
	rc = UpnpRegisterClient(CtrlPointCallbackEventHandler,
		&ctrlpt_handle,
		&ctrlpt_handle);
	if (rc != UPNP_E_SUCCESS) {
		Util_Print("Error registering CP: %d\n", rc);
		UpnpFinish();

		return ERROR;
	}

	Util_Print("Control Point Registered\n");

	CtrlPointRefresh();

	/* start a timer thread */
	ithread_create(&timer_thread, NULL, CtrlPointTimerLoop, NULL);
	ithread_detach(timer_thread);

	return SUCCESS;
}

int CtrlPointStop(void)
{
	CtrlPointTimerLoopRun = 0;
	CtrlPointRemoveAll();
	UpnpUnRegisterClient(ctrlpt_handle);
	UpnpFinish();
	Util_Finish();
        destroy_upnp_firewall_rules(isIPv6Mode);
        destroy_upnp_ssdp_firewall_rules(isIPv6Mode);

	return SUCCESS;
}

void AddAnyPortMapping(int devnum)
{
	const char *names[6] = {
		"NewRemoteHost",
		"NewExternalPort",
		"NewProtocol",
		"NewInternalPort",
		"NewInternalClient",
		"NewLeaseDuration"
	};

	char *values[6];
	int ret = UPNP_E_SUCCESS;
	Util_Print("Send AddAnyPortMapping action\n");
	values[0] = get_amx_acs_ip() ? get_amx_acs_ip() : "0.0.0.0";
	values[1] = ExternalPort;
	values[2] = UPNP_PROTOCOL;
	values[3] = ListenPort;
	values[4] = (char *)UpnpGetServerIpAddress();
	values[5] = DEFAULT_TIMEOUT;

	ret = CtrlPointSendAction(0, devnum, "AddAnyPortMapping", names, values, 6);
	if (ret != UPNP_E_SUCCESS)
	{
		Util_Print("Error execute AddAnyPortMapping %d\n", ret);
	}

}

void AddPortMapping(int devnum)
{
	const char *names[6] = {
		"NewRemoteHost",
		"NewExternalPort",
		"NewProtocol",
		"NewInternalPort",
		"NewInternalClient",
		"NewLeaseDuration"
	};

	char *values[6];
	int ret = UPNP_E_SUCCESS;
	Util_Print("Send AddPortMapping action\n");
	values[0] = get_amx_acs_ip() ? get_amx_acs_ip() : "0.0.0.0";
	values[1] = ExternalPort;
	values[2] = UPNP_PROTOCOL;
	values[3] = ListenPort;
	values[4] = (char *)UpnpGetServerIpAddress();
	values[5] = DEFAULT_TIMEOUT;

	ret = CtrlPointSendAction(1, devnum, "AddPortMapping", names, values, 6);
	if (ret != UPNP_E_SUCCESS)
	{
		Util_Print("Error execute AddPortMapping %d\n", ret);
	}
}

void GetSpecificPortMappingEntry(int devnum)
{
	const char *names[3] = {
		"NewRemoteHost",
		"NewExternalPort",
		"NewProtocol"
	};

	char *values[3];
	char strport[6] = {0};
	int ret = UPNP_E_SUCCESS;
	Util_Print("Send GetSpecificPortMappingEntry action\n");
	values[0] = get_amx_acs_ip() ? get_amx_acs_ip() : "0.0.0.0";
	snprintf(strport, 6, "%hu", iExternalPort);
	values[1] = strport;
	values[2] = UPNP_PROTOCOL;

	ret = CtrlPointSendAction(1, devnum, "GetSpecificPortMappingEntry", names,
		values, 3);
	if (ret != UPNP_E_SUCCESS)
	{
		Util_Print("Error execute GetSpecificPortMappingEntry %d\n", ret);
	}
}

void AddPinhole(int devnum)
{
	 const char *names[6] = {
		"RemoteHost",
		"RemotePort",
		"Protocol",
		"InternalPort",
		"InternalClient",
		"LeaseTime"
	};

	char *values[6];
	int ret = UPNP_E_SUCCESS;
	Util_Print("Send AddPinhole action\n");
	values[0] = LocalIp6;
	values[1] = ExternalPort;
	values[2] = "6";
	values[3] = ListenPort;
	values[4] = (char *)UpnpGetServerIp6Address();
	values[5] = DEFAULT_TIMEOUT;

	ret = CtrlPointSendAction(2, devnum, "AddPinhole", names, values, 6);
	if (ret != UPNP_E_SUCCESS)
	{
		Util_Print("Error execute AddPinhole %d\n", ret);
	}
}

void UpdatePinhole(int devnum)
{
	 const char *names[2] = {
		"UniqueID",
		"NewLeaseTime"
	};

	char *values[2];
	int ret = UPNP_E_SUCCESS;
	Util_Print("Send UpdatePinhole action\n");
	values[0] = NULL;
	values[1] = DEFAULT_TIMEOUT;

	ret = CtrlPointSendAction(2, devnum, "UpdatePinhole", names, values, 2);
	if (ret != UPNP_E_SUCCESS)
	{
		Util_Print("Error execute UpdatePinhole %d\n", ret);
	}
}

static void *keepalive_thread(void *arg) {
	keepalive_entry *entry = (keepalive_entry *)arg;
	int devnum = entry->devnum;
	refresh_func_t func = entry->func;

	int time_counter = 0;
	int sleep_time = atoi(DEFAULT_TIMEOUT) - KEEPALIVE_REFRESH_DELTA;
	if (sleep_time < 1) sleep_time = 1;

	while (CtrlPointTimerLoopRun) {
		sleep(1);

		pthread_mutex_lock(&timers_mutex);
		if (entry->reset_counter) {
			time_counter = 0;
			entry->reset_counter = 0;
		}
		pthread_mutex_unlock(&timers_mutex);

		time_counter++;
		if (time_counter > sleep_time)
		{
			Util_Print("[Keepalive] Refresh for dev %d\n", devnum);
			time_counter = 0;
			func(devnum);
		}
	}

	pthread_mutex_lock(&timers_mutex);
	entry->active = 0;
	pthread_mutex_unlock(&timers_mutex);
	Util_Print("[Keepalive] Timer thread for device %d has exited\n", devnum);

	return NULL;
}

void start_keepalive_timer(int devnum, refresh_func_t func) {
	pthread_mutex_lock(&timers_mutex);

	for (int i = 0; i < MAX_KEEPALIVE_THREADS; i++) {
		if (timers[i].active && timers[i].devnum == devnum && timers[i].func == func) {
			timers[i].reset_counter = 1;
			pthread_mutex_unlock(&timers_mutex);
			Util_Print("[Keepalive] Timer already running for dev %d\n", devnum);
			return;
		}
	}

	int slot = -1;
	for (int i = 0; i < MAX_KEEPALIVE_THREADS; i++) {
		if (!timers[i].active) {
			slot = i;
			break;
		}
	}

	if (slot == -1) {
		pthread_mutex_unlock(&timers_mutex);
		Util_Print("[Keepalive] No free slot for new timer\n");
		return;
	}

	timers[slot].devnum = devnum;
	timers[slot].func = func;
	timers[slot].active = 1;

	pthread_mutex_unlock(&timers_mutex);

	pthread_t tid;
	if (pthread_create(&tid, NULL, keepalive_thread, &timers[slot]) == 0) {
		pthread_detach(tid);
		Util_Print("[Keepalive] Started timer for dev %d\n", devnum);
	} else {
		pthread_mutex_lock(&timers_mutex);
		timers[slot].active = 0;
		pthread_mutex_unlock(&timers_mutex);
	}
}

int main(int argc, char **argv)
{
	char *iface = "br-lan";
	int rc;
	int i = 0;
	int sig;
	sigset_t sigs_to_catch;

	Util_Initialize(linux_print);

	/* Parse options */
	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-v") == 0) {
			verbose = 1;
		} else if (strcmp(argv[i], "-i") == 0) {
			iface = argv[++i];
		} else if (strcmp(argv[i], "-help") == 0) {
			Util_Print(
				"Usage: %s -i interface -help (this message)\n",
				argv[0]);
			Util_Print("\tinterface:     interface address "
					"of the control point\n"
					"\t\te.g.: eth0\n");
			return 1;
		}
	}

	UpdateRemotePorti(iExternalPort);

	if (init_amx()) {
		Util_Print("Error on init AMX\n");
	} else {
		char* url = NULL;
		Util_Print("Waiting for interface '%s'\n", iface);
		while (UpnpGetIfInfo(iface)) {
			sleep(1);
		}
		sleep(5);
		Util_Print("Interface '%s' is OK\n", iface);
		Util_Print("Waiting for object ManagementServer\n");
		while(wait_amx_object() != 0) {
			sleep(1);
		}
		Util_Print("ManagementServer is OK\n");
		unsigned short port = get_amx_agent_port();
		snprintf(ListenPort, 6, "%hu", port);
		Util_Print("Waiting for active ManagementServer.URL\n");
		while (((url = get_amx_agent_url()) == NULL) || (strlen(url) == 0)) {
			sleep(1);
		}
		if (6 == get_amx_agent_protocol()) {
			isIPv6Mode |= 1;
		}
		Util_Print("ManagementServer.URL is OK\nWork mode IPv%d\n",
			isIPv6Mode ? 6 : 4);
		if (isIPv6Mode) {
			Util_Print("Waiting for active IPv6 interface\n");
			while (get_amx_agent_is_set_ip6() == 0) {
				sleep(1);
			}
			LocalIp6 = get_amx_agent_ip6();
			if (LocalIp6)
				Util_Print("Local IPv6 %s\n", LocalIp6);
		} else {
			Util_Print("Waiting for active IPv4 interface\n");
			while (get_amx_agent_is_set_ip4() == 0) {
				sleep(1);
			}
		}
		Util_Print("Done\n");
	}

	rc = CtrlPointStart(iface, NULL, 0);
	if (rc != SUCCESS) {
		Util_Print("Error starting UPnP GW Control Point\n");
		return rc;
	}

	/* Catch Ctrl-C and properly shutdown */
	sigemptyset(&sigs_to_catch);
	sigaddset(&sigs_to_catch, SIGINT);
	sigwait(&sigs_to_catch, &sig);
	Util_Print("Shutting down on signal %d...\n", sig);
	rc = CtrlPointStop();

	return rc;
}
