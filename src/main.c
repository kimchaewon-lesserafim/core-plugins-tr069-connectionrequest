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

/*!
 * \addtogroup Upnp
 *
 * @{
 *
 * \name Control Point Module
 *
 * @{
 *
 * \file
 */

#include "ctrlpt.h"

#include "upnp.h"

/*!
 * Mutex for protecting the global device list in a multi-threaded,
 * asynchronous environment. All functions should lock this mutex before
 * reading or writing the device list.
 */
ithread_mutex_t DeviceListMutex;

UpnpClient_Handle ctrlpt_handle = -1;

/*! Device type for device. */
const char DeviceType[] = "urn:schemas-upnp-org:device:device:1";

/*! Service names.*/
const char *ServiceName[] = {"Control", "Picture"};

/*!
   Global arrays for storing variable names and counts for
   Control and Picture services
 */
const char *VarName[SERVICE_SERVCOUNT][MAXVARS] = {
	{"Power", "Channel", "Volume", ""},
	{"Color", "Tint", "Contrast", "Brightness"}};
char VarCount[SERVICE_SERVCOUNT] = {
	CONTROL_VARCOUNT, PICTURE_VARCOUNT};

/*!
   Timeout to request during subscriptions
 */
int default_timeout = 1801;

/*!
   The first node in the global device list, or NULL if empty
 */
struct DeviceNode *GlobalDeviceList = NULL;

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
 * CtrlPointGetVar
 *
 * Description:
 *       Send a GetVar request to the specified service of a device.
 *
 * Parameters:
 *   service -- The service
 *   devnum -- The number of the device (order in the list,
 *             starting with 1)
 *   varname -- The name of the variable to request.
 *
 ********************************************************************************/
int CtrlPointGetVar(int service, int devnum, const char *varname)
{
	struct DeviceNode *devnode;
	int rc;

	ithread_mutex_lock(&DeviceListMutex);

	rc = CtrlPointGetDevice(devnum, &devnode);

	if (SUCCESS == rc) {
		rc = UpnpGetServiceVarStatusAsync(ctrlpt_handle,
			devnode->device.Service[service].ControlURL,
			varname,
			CtrlPointCallbackEventHandler,
			NULL);
		if (rc != UPNP_E_SUCCESS) {
			Util_Print(
				"Error in UpnpGetServiceVarStatusAsync -- %d\n",
				rc);
			rc = ERROR;
		}
	}

	ithread_mutex_unlock(&DeviceListMutex);

	return rc;
}

int CtrlPointGetPower(int devnum)
{
	return CtrlPointGetVar(SERVICE_CONTROL, devnum, "Power");
}

int CtrlPointGetChannel(int devnum)
{
	return CtrlPointGetVar(SERVICE_CONTROL, devnum, "Channel");
}

int CtrlPointGetVolume(int devnum)
{
	return CtrlPointGetVar(SERVICE_CONTROL, devnum, "Volume");
}

int CtrlPointGetColor(int devnum)
{
	return CtrlPointGetVar(SERVICE_PICTURE, devnum, "Color");
}

int CtrlPointGetTint(int devnum)
{
	return CtrlPointGetVar(SERVICE_PICTURE, devnum, "Tint");
}

int CtrlPointGetContrast(int devnum)
{
	return CtrlPointGetVar(SERVICE_PICTURE, devnum, "Contrast");
}

int CtrlPointGetBrightness(int devnum)
{
	return CtrlPointGetVar(SERVICE_PICTURE, devnum, "Brightness");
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
 * CtrlPointSendActionNumericArg
 *
 * Description:Send an action with one argument to a device in the global device
 *list.
 *
 * Parameters:
 *   devnum -- The number of the device (order in the list, starting with 1)
 *   service -- SERVICE_CONTROL or SERVICE_PICTURE
 *   actionName -- The device action, i.e., "SetChannel"
 *   paramName -- The name of the parameter that is being passed
 *   paramValue -- Actual value of the parameter being passed
 *
 ********************************************************************************/
int CtrlPointSendActionNumericArg(int devnum,
	int service,
	const char *actionName,
	const char *paramName,
	int paramValue)
{
	char param_val_a[50];
	char *param_val = param_val_a;

	sprintf(param_val_a, "%d", paramValue);
	return CtrlPointSendAction(
		service, devnum, actionName, &paramName, &param_val, 1);
}

int CtrlPointSendPowerOn(int devnum)
{
	return CtrlPointSendAction(
		SERVICE_CONTROL, devnum, "PowerOn", NULL, NULL, 0);
}

int CtrlPointSendPowerOff(int devnum)
{
	return CtrlPointSendAction(
		SERVICE_CONTROL, devnum, "PowerOff", NULL, NULL, 0);
}

int CtrlPointSendSetChannel(int devnum, int channel)
{
	return CtrlPointSendActionNumericArg(
		devnum, SERVICE_CONTROL, "SetChannel", "Channel", channel);
}

int CtrlPointSendSetVolume(int devnum, int volume)
{
	return CtrlPointSendActionNumericArg(
		devnum, SERVICE_CONTROL, "SetVolume", "Volume", volume);
}

int CtrlPointSendSetColor(int devnum, int color)
{
	return CtrlPointSendActionNumericArg(
		devnum, SERVICE_PICTURE, "SetColor", "Color", color);
}

int CtrlPointSendSetTint(int devnum, int tint)
{
	return CtrlPointSendActionNumericArg(
		devnum, SERVICE_PICTURE, "SetTint", "Tint", tint);
}

int CtrlPointSendSetContrast(int devnum, int contrast)
{
	return CtrlPointSendActionNumericArg(devnum,
		SERVICE_PICTURE,
		"SetContrast",
		"Contrast",
		contrast);
}

int CtrlPointSendSetBrightness(int devnum, int brightness)
{
	return CtrlPointSendActionNumericArg(devnum,
		SERVICE_PICTURE,
		"SetBrightness",
		"Brightness",
		brightness);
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
void CtrlPointAddDevice(
	IXML_Document *DescDoc, const char *location, int expires)
{
	char *deviceType = NULL;
	char *friendlyName = NULL;
	char *presURL = NULL;
	char *baseURL = NULL;
	char *relURL = NULL;
	char *UDN = NULL;
	char *serviceId[SERVICE_SERVCOUNT] = {NULL, NULL};
	char *eventURL[SERVICE_SERVCOUNT] = {NULL, NULL};
	char *controlURL[SERVICE_SERVCOUNT] = {NULL, NULL};
	Upnp_SID eventSID[SERVICE_SERVCOUNT];
	int TimeOut[SERVICE_SERVCOUNT];
	struct DeviceNode *deviceNode;
	struct DeviceNode *tmpdevnode;
	int ret = 1;
	int found = 0;
	int service;
	int var;

	TimeOut[0] = default_timeout;
	TimeOut[1] = default_timeout;
	ithread_mutex_lock(&DeviceListMutex);

	/* Read key elements from description document */
	UDN = Util_GetFirstDocumentItem(DescDoc, "UDN");
	deviceType = Util_GetFirstDocumentItem(DescDoc, "deviceType");
	friendlyName = Util_GetFirstDocumentItem(DescDoc, "friendlyName");
	baseURL = Util_GetFirstDocumentItem(DescDoc, "URLBase");
	relURL = Util_GetFirstDocumentItem(DescDoc, "presentationURL");

	ret = UpnpResolveURL2((baseURL ? baseURL : location), relURL, &presURL);

	if (UPNP_E_SUCCESS != ret)
		Util_Print("Error generating presURL from %s + %s\n",
			baseURL,
			relURL);

	if (strcmp(deviceType, DeviceType) == 0) {
		Util_Print("Found device\n");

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
				if (Util_FindAndParseService(DescDoc,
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
				} else {
					Util_Print("Error: Could not "
							 "find Service: %s\n",
						ServiceType[service]);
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
	if (baseURL)
		free(baseURL);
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
				break;
			}
		}
		tmpdevnode = tmpdevnode->next;
	}

	ithread_mutex_unlock(&DeviceListMutex);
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

void CtrlPointHandleGetVar(
	const char *controlURL, const char *varName, const DOMString varValue)
{

	struct DeviceNode *tmpdevnode;
	int service;

	ithread_mutex_lock(&DeviceListMutex);

	tmpdevnode = GlobalDeviceList;
	while (tmpdevnode) {
		for (service = 0; service < SERVICE_SERVCOUNT; service++) {
			if (strcmp(tmpdevnode->device.Service[service]
					    .ControlURL,
				    controlURL) == 0) {
				Util_StateUpdate(varName,
					varValue,
					tmpdevnode->device.UDN,
					GET_VAR_COMPLETE);
				break;
			}
		}
		tmpdevnode = tmpdevnode->next;
	}

	ithread_mutex_unlock(&DeviceListMutex);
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

	Util_PrintEvent(EventType, Event);
	switch (EventType) {
	/* SSDP Stuff */
	case UPNP_DISCOVERY_ADVERTISEMENT_ALIVE:
	case UPNP_DISCOVERY_SEARCH_RESULT: {
		const UpnpDiscovery *d_event = (UpnpDiscovery *)Event;
		IXML_Document *DescDoc = NULL;
		const char *location = NULL;
		int errCode = UpnpDiscovery_get_ErrCode(d_event);

		if (errCode != UPNP_E_SUCCESS) {
			Util_Print(
				"Error in Discovery Callback -- %d\n", errCode);
		}

		location = UpnpString_get_String(
			UpnpDiscovery_get_Location(d_event));
		errCode = UpnpDownloadXmlDoc(location, &DescDoc);
		if (errCode != UPNP_E_SUCCESS) {
			Util_Print("Error obtaining device description "
					 "from %s -- error = %d\n",
				location,
				errCode);
		} else {
			CtrlPointAddDevice(DescDoc,
				location,
				UpnpDiscovery_get_Expires(d_event));
		}
		if (DescDoc) {
			ixmlDocument_free(DescDoc);
		}
		CtrlPointPrintList();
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
		if (errCode != UPNP_E_SUCCESS) {
			Util_Print(
				"Error in  Action Complete Callback -- %d\n",
				errCode);
		}
		/* No need for any processing here, just print out results.
		 * Service state table updates are handled by events. */
		break;
	}
	case UPNP_CONTROL_GET_VAR_COMPLETE: {
		UpnpStateVarComplete *sv_event = (UpnpStateVarComplete *)Event;
		int errCode = UpnpStateVarComplete_get_ErrCode(sv_event);
		if (errCode != UPNP_E_SUCCESS) {
			Util_Print(
				"Error in Get Var Complete Callback -- %d\n",
				errCode);
		} else {
			CtrlPointHandleGetVar(
				UpnpString_get_String(
					UpnpStateVarComplete_get_CtrlUrl(
						sv_event)),
				UpnpString_get_String(
					UpnpStateVarComplete_get_StateVarName(
						sv_event)),
				UpnpStateVarComplete_get_CurrentVal(sv_event));
		}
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
		Util_Print("WinCEStart: UpnpInit2() Error: %d\n", rc);
		if (!combo) {
			UpnpFinish();

			return ERROR;
		}
	}

	Util_Print("UPnP Initialized\n"
			 "\tipv4 address = %s port = %u\n"
			 "\tipv6 address = %s port = %u\n"
			 "\tipv6ulagua address = %s port = %u\n",
		UpnpGetServerIpAddress(), UpnpGetServerPort(),
		UpnpGetServerIp6Address(), UpnpGetServerPort6(),
		UpnpGetServerUlaGuaIp6Address(), UpnpGetServerUlaGuaPort6());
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

	return SUCCESS;
}

void CtrlPointPrintShortHelp(void)
{
	Util_Print("Commands:\n"
			 "  Help\n"
			 "  HelpFull\n"
			 "  ListDev\n"
			 "  Refresh\n"
			 "  PrintDev      <devnum>\n"
			 "  PowerOn       <devnum>\n"
			 "  PowerOff      <devnum>\n"
			 "  SetChannel    <devnum> <channel>\n"
			 "  SetVolume     <devnum> <volume>\n"
			 "  SetColor      <devnum> <color>\n"
			 "  SetTint       <devnum> <tint>\n"
			 "  SetContrast   <devnum> <contrast>\n"
			 "  SetBrightness <devnum> <brightness>\n"
			 "  CtrlAction    <devnum> <action>\n"
			 "  PictAction    <devnum> <action>\n"
			 "  CtrlGetVar    <devnum> <varname>\n"
			 "  PictGetVar    <devnum> <action>\n"
			 "  Exit\n");
}

void CtrlPointPrintLongHelp(void)
{
	Util_Print(
		"\n"
		"******************************\n"
		"* Control Point Help Info *\n"
		"******************************\n"
		"\n"
		"This control point application automatically searches\n"
		"for and subscribes to the services of television device "
		"emulator\n"
		"devices, described in the devicedesc.xml description "
		"document.\n"
		"It also registers itself as a device.\n"
		"\n"
		"Commands:\n"
		"  Help\n"
		"       Print this help info.\n"
		"  ListDev\n"
		"       Print the current list of Device Emulators that "
		"this\n"
		"         control point is aware of.  Each device is preceded "
		"by a\n"
		"         device number which corresponds to the devnum "
		"argument of\n"
		"         commands listed below.\n"
		"  Refresh\n"
		"       Delete all of the devices from the device list and "
		"issue new\n"
		"         search request to rebuild the list from scratch.\n"
		"  PrintDev       <devnum>\n"
		"       Print the state table for the device <devnum>.\n"
		"         e.g., 'PrintDev 1' prints the state table for the "
		"first\n"
		"         device in the device list.\n"
		"  PowerOn        <devnum>\n"
		"       Sends the PowerOn action to the Control Service of\n"
		"         device <devnum>.\n"
		"  PowerOff       <devnum>\n"
		"       Sends the PowerOff action to the Control Service of\n"
		"         device <devnum>.\n"
		"  SetChannel     <devnum> <channel>\n"
		"       Sends the SetChannel action to the Control Service of\n"
		"         device <devnum>, requesting the channel to be "
		"changed\n"
		"         to <channel>.\n"
		"  SetVolume      <devnum> <volume>\n"
		"       Sends the SetVolume action to the Control Service of\n"
		"         device <devnum>, requesting the volume to be "
		"changed\n"
		"         to <volume>.\n"
		"  SetColor       <devnum> <color>\n"
		"       Sends the SetColor action to the Control Service of\n"
		"         device <devnum>, requesting the color to be changed\n"
		"         to <color>.\n"
		"  SetTint        <devnum> <tint>\n"
		"       Sends the SetTint action to the Control Service of\n"
		"         device <devnum>, requesting the tint to be changed\n"
		"         to <tint>.\n"
		"  SetContrast    <devnum> <contrast>\n"
		"       Sends the SetContrast action to the Control Service "
		"of\n"
		"         device <devnum>, requesting the contrast to be "
		"changed\n"
		"         to <contrast>.\n"
		"  SetBrightness  <devnum> <brightness>\n"
		"       Sends the SetBrightness action to the Control Service "
		"of\n"
		"         device <devnum>, requesting the brightness to be "
		"changed\n"
		"         to <brightness>.\n"
		"  CtrlAction     <devnum> <action>\n"
		"       Sends an action request specified by the string "
		"<action>\n"
		"         to the Control Service of device <devnum>.  This "
		"command\n"
		"         only works for actions that have no arguments.\n"
		"         (e.g., \"CtrlAction 1 IncreaseChannel\")\n"
		"  PictAction     <devnum> <action>\n"
		"       Sends an action request specified by the string "
		"<action>\n"
		"         to the Picture Service of device <devnum>.  This "
		"command\n"
		"         only works for actions that have no arguments.\n"
		"         (e.g., \"PictAction 1 DecreaseContrast\")\n"
		"  CtrlGetVar     <devnum> <varname>\n"
		"       Requests the value of a variable specified by the "
		"string <varname>\n"
		"         from the Control Service of device <devnum>.\n"
		"         (e.g., \"CtrlGetVar 1 Volume\")\n"
		"  PictGetVar     <devnum> <action>\n"
		"       Requests the value of a variable specified by the "
		"string <varname>\n"
		"         from the Picture Service of device <devnum>.\n"
		"         (e.g., \"PictGetVar 1 Tint\")\n"
		"  Exit\n"
		"       Exits the control point application.\n");
}

/*! Tags for valid commands issued at the command prompt. */
enum cmdloop_cmds
{
	PRTHELP = 0,
	PRTFULLHELP,
	POWON,
	POWOFF,
	SETCHAN,
	SETVOL,
	SETCOL,
	SETTINT,
	SETCONT,
	SETBRT,
	CTRLACTION,
	PICTACTION,
	CTRLGETVAR,
	PICTGETVAR,
	PRTDEV,
	LSTDEV,
	REFRESH,
	EXITCMD
};

/*! Data structure for parsing commands from the command line. */
struct cmdloop_commands
{
	/* the string  */
	const char *str;
	/* the command */
	int cmdnum;
	/* the number of arguments */
	int numargs;
	/* the args */
	const char *args;
} cmdloop_commands;

/*! Mappings between command text names, command tag,
 * and required command arguments for command line
 * commands */
static struct cmdloop_commands cmdloop_cmdlist[] = {{"Help", PRTHELP, 1, ""},
	{"HelpFull", PRTFULLHELP, 1, ""},
	{"ListDev", LSTDEV, 1, ""},
	{"Refresh", REFRESH, 1, ""},
	{"PrintDev", PRTDEV, 2, "<devnum>"},
	{"PowerOn", POWON, 2, "<devnum>"},
	{"PowerOff", POWOFF, 2, "<devnum>"},
	{"SetChannel", SETCHAN, 3, "<devnum> <channel (int)>"},
	{"SetVolume", SETVOL, 3, "<devnum> <volume (int)>"},
	{"SetColor", SETCOL, 3, "<devnum> <color (int)>"},
	{"SetTint", SETTINT, 3, "<devnum> <tint (int)>"},
	{"SetContrast", SETCONT, 3, "<devnum> <contrast (int)>"},
	{"SetBrightness", SETBRT, 3, "<devnum> <brightness (int)>"},
	{"CtrlAction", CTRLACTION, 2, "<devnum> <action (string)>"},
	{"PictAction", PICTACTION, 2, "<devnum> <action (string)>"},
	{"CtrlGetVar", CTRLGETVAR, 2, "<devnum> <varname (string)>"},
	{"PictGetVar", PICTGETVAR, 2, "<devnum> <varname (string)>"},
	{"Exit", EXITCMD, 1, ""}};

void CtrlPointPrintCommands(void)
{
	int i;
	int numofcmds = (sizeof cmdloop_cmdlist) / sizeof(cmdloop_commands);

	Util_Print("Valid Commands:\n");
	for (i = 0; i < numofcmds; ++i) {
		Util_Print("  %-14s %s\n",
			cmdloop_cmdlist[i].str,
			cmdloop_cmdlist[i].args);
	}
	Util_Print("\n");
}

void *CtrlPointCommandLoop(void *args)
{
	char cmdline[100];
	char *s;
	(void)args;

	while (1) {
		Util_Print("\n>> ");
		s = fgets(cmdline, 100, stdin);
		if (!s)
			break;
		CtrlPointProcessCommand(cmdline);
	}

	return NULL;
}

int CtrlPointProcessCommand(char *cmdline)
{
	char cmd[100];
	char strarg[100];
	int arg_val_err = -99999;
	int arg1 = arg_val_err;
	int arg2 = arg_val_err;
	int cmdnum = -1;
	int numofcmds = (sizeof cmdloop_cmdlist) / sizeof(cmdloop_commands);
	int cmdfound = 0;
	int i;
	int rc;
	int invalidargs = 0;
	int validargs;

	validargs = sscanf(cmdline, "%s %d %d", cmd, &arg1, &arg2);
	for (i = 0; i < numofcmds; ++i) {
		if (strcasecmp(cmd, cmdloop_cmdlist[i].str) == 0) {
			cmdnum = cmdloop_cmdlist[i].cmdnum;
			cmdfound++;
			if (validargs != cmdloop_cmdlist[i].numargs)
				invalidargs++;
			break;
		}
	}
	if (!cmdfound) {
		Util_Print("Command not found; try 'Help'\n");
		return SUCCESS;
	}
	if (invalidargs) {
		Util_Print("Invalid arguments; try 'Help'\n");
		return SUCCESS;
	}
	switch (cmdnum) {
	case PRTHELP:
		CtrlPointPrintShortHelp();
		break;
	case PRTFULLHELP:
		CtrlPointPrintLongHelp();
		break;
	case POWON:
		CtrlPointSendPowerOn(arg1);
		break;
	case POWOFF:
		CtrlPointSendPowerOff(arg1);
		break;
	case SETCHAN:
		CtrlPointSendSetChannel(arg1, arg2);
		break;
	case SETVOL:
		CtrlPointSendSetVolume(arg1, arg2);
		break;
	case SETCOL:
		CtrlPointSendSetColor(arg1, arg2);
		break;
	case SETTINT:
		CtrlPointSendSetTint(arg1, arg2);
		break;
	case SETCONT:
		CtrlPointSendSetContrast(arg1, arg2);
		break;
	case SETBRT:
		CtrlPointSendSetBrightness(arg1, arg2);
		break;
	case CTRLACTION:
		/* re-parse commandline since second arg is string. */
		validargs = sscanf(cmdline, "%s %d %s", cmd, &arg1, strarg);
		if (validargs == 3)
			CtrlPointSendAction(SERVICE_CONTROL,
				arg1,
				strarg,
				NULL,
				NULL,
				0);
		else
			invalidargs++;
		break;
	case PICTACTION:
		/* re-parse commandline since second arg is string. */
		validargs = sscanf(cmdline, "%s %d %s", cmd, &arg1, strarg);
		if (validargs == 3)
			CtrlPointSendAction(SERVICE_PICTURE,
				arg1,
				strarg,
				NULL,
				NULL,
				0);
		else
			invalidargs++;
		break;
	case CTRLGETVAR:
		/* re-parse commandline since second arg is string. */
		validargs = sscanf(cmdline, "%s %d %s", cmd, &arg1, strarg);
		if (validargs == 3)
			CtrlPointGetVar(SERVICE_CONTROL, arg1, strarg);
		else
			invalidargs++;
		break;
	case PICTGETVAR:
		/* re-parse commandline since second arg is string. */
		validargs = sscanf(cmdline, "%s %d %s", cmd, &arg1, strarg);
		if (validargs == 3)
			CtrlPointGetVar(SERVICE_PICTURE, arg1, strarg);
		else
			invalidargs++;
		break;
	case PRTDEV:
		CtrlPointPrintDevice(arg1);
		break;
	case LSTDEV:
		CtrlPointPrintList();
		break;
	case REFRESH:
		CtrlPointRefresh();
		break;
	case EXITCMD:
		rc = CtrlPointStop();
		exit(rc);
		break;
	default:
		Util_Print("Command not implemented; see 'Help'\n");
		break;
	}
	if (invalidargs)
		Util_Print("Invalid args in command; see 'Help'\n");

	return SUCCESS;
}

/*! @} Control Point Module */

/*! @} Upnp */
