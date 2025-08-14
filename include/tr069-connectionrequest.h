#ifndef UPNP_CTRLPT_H
#define UPNP_CTRLPT_H

/**************************************************************************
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
 **************************************************************************/

/*!
 * \addtogroup Upnp
 *
 * @{
 *
 * \name Contro Point API
 *
 * @{
 *
 * \file
 */

#ifdef __cplusplus
extern "C" {
#endif

#include "util.h"

#include "upnp.h"
#include "UpnpString.h"
#include "upnptools.h"

#include <signal.h>
#include <stdarg.h>
#include <stdio.h>

#define SERVICE_SERVCOUNT	2
#define SERVICE_CONTROL	0
#define SERVICE_PICTURE	1

#define CONTROL_VARCOUNT	3
#define CONTROL_POWER	0
#define CONTROL_CHANNEL	1
#define CONTROL_VOLUME	2

#define PICTURE_VARCOUNT	4
#define PICTURE_COLOR	0
#define PICTURE_TINT		1
#define PICTURE_CONTRAST	2
#define PICTURE_BRIGHTNESS	3

#define MAX_VAL_LEN		5

#define SUCCESS		0
#define ERROR		(-1)
#define WARNING		1

/* This should be the maximum VARCOUNT from above */
#define MAXVARS		PICTURE_VARCOUNT

extern const char *ServiceName[];
extern const char *VarName[SERVICE_SERVCOUNT][MAXVARS];
extern char VarCount[];

struct service {
    char ServiceId[NAME_SIZE];
    char ServiceType[NAME_SIZE];
    char *VariableStrVal[MAXVARS];
    char EventURL[NAME_SIZE];
    char ControlURL[NAME_SIZE];
    char SID[NAME_SIZE];
};

extern struct DeviceNode *GlobalDeviceList;

struct Device {
    char UDN[250];
    char DescDocURL[250];
    char FriendlyName[250];
    char PresURL[250];
    int  AdvrTimeOut;
    struct service Service[SERVICE_SERVCOUNT];
};

struct DeviceNode {
    struct Device device;
    struct DeviceNode *next;
};

extern ithread_mutex_t DeviceListMutex;

extern UpnpClient_Handle ctrlpt_handle;

void	CtrlPointPrintHelp(void);
int		CtrlPointDeleteNode(struct DeviceNode *);
int		CtrlPointRemoveDevice(const char *);
int		CtrlPointRemoveAll(void);
int		CtrlPointRefresh(void);

int		CtrlPointSendAction(int, int, const char *, const char **, char **, int);
int		CtrlPointSendActionNumericArg(int devnum, int service, const char *actionName, const char *paramName, int paramValue);
int		CtrlPointSendPowerOn(int devnum);
int		CtrlPointSendPowerOff(int devnum);
int		CtrlPointSendSetChannel(int, int);
int		CtrlPointSendSetVolume(int, int);
int		CtrlPointSendSetColor(int, int);
int		CtrlPointSendSetTint(int, int);
int		CtrlPointSendSetContrast(int, int);
int		CtrlPointSendSetBrightness(int, int);

int		CtrlPointGetVar(int, int, const char *);
int		CtrlPointGetPower(int devnum);
int		CtrlPointGetChannel(int);
int		CtrlPointGetVolume(int);
int		CtrlPointGetColor(int);
int		CtrlPointGetTint(int);
int		CtrlPointGetContrast(int);
int		CtrlPointGetBrightness(int);

int		CtrlPointGetDevice(int, struct DeviceNode **);
int		CtrlPointPrintList(void);
int		CtrlPointPrintDevice(int);
void	CtrlPointAddDevice(IXML_Document *, const char *, int); 
void    CtrlPointHandleGetVar(const char *, const char *, const DOMString);

/*!
 * \brief Update a state table. Called when an event is received.
 *
 * Note: this function is NOT thread save. It must be called from another
 * function that has locked the global device list.
 **/
void StateUpdate(
	/*! [in] The UDN of the parent device. */
	char *UDN,
	/*! [in] The service state table to update. */
	int Service,
	/*! [out] DOM document representing the XML received with the event. */
	IXML_Document *ChangedVariables,
	/*! [out] pointer to the state table for the  service to update. */
	char **State);

void	CtrlPointHandleEvent(const char *, int, IXML_Document *); 
void	CtrlPointHandleSubscribeUpdate(const char *, const Upnp_SID, int); 
int		CtrlPointCallbackEventHandler(Upnp_EventType, const void *, void *);

/*!
 * \brief Checks the advertisement each device in the global device list.
 *
 * If an advertisement expires, the device is removed from the list.
 *
 * If an advertisement is about to expire, a search request is sent for that
 * device.
 */
void CtrlPointVerifyTimeouts(
	/*! [in] The increment to subtract from the timeouts each time the
	 * function is called. */
	int incr);

void	CtrlPointPrintCommands(void);
void*	CtrlPointCommandLoop(void *);
int		CtrlPointStart(char* iface, state_update updateFunctionPtr, int combo);
int		CtrlPointStop(void);
int		CtrlPointProcessCommand(char *cmdline);

/*!
 * \brief Print help info for this application.
 */
void CtrlPointPrintShortHelp(void);

/*!
 * \brief Print long help info for this application.
 */
void CtrlPointPrintLongHelp(void);

/*!
 * \briefPrint the list of valid command line commands to the user
 */
void CtrlPointPrintCommands(void);

/*!
 * \brief Function that receives commands from the user at the command prompt
 * during the lifetime of the device, and calls the appropriate
 * functions for those commands.
 */
void *CtrlPointCommandLoop(void *args);

/*!
 * \brief
 */
int CtrlPointProcessCommand(char *cmdline);

#ifdef __cplusplus
};
#endif


/*! @} Device */

/*! @} Upnp */

#endif /* UPNP_CTRLPT_H */
