/* Descriptor layout adapted from the LUFA 170418 VirtualSerial demo.
 * Copyright 2017 Dean Camera (dean [at] fourwalledcubicle [dot] com).
 * Permission to use, copy, modify, distribute, and sell this software and its
 * documentation for any purpose is hereby granted without fee, provided that
 * the above copyright notice appear in all copies and that both that the
 * copyright notice and this permission notice and warranty disclaimer appear
 * in supporting documentation, and that the name of the author not be used in
 * advertising or publicity pertaining to distribution of the software without
 * specific, written prior permission.
 * The author disclaims all warranties with regard to this software, including
 * all implied warranties of merchantability and fitness. In no event shall the
 * author be liable for any special, indirect or consequential damages or any
 * damages whatsoever resulting from loss of use, data or profits, whether in
 * an action of contract, negligence or other tortious action, arising out of or
 * in connection with the use or performance of this software.
 */
#include "Descriptors.h"

#ifndef USB_VID
#error "Supply an authorized USB_VID; use BENCH_PRIVATE_TEST=1 only in a private lab."
#endif
#ifndef USB_PID
#error "Supply an authorized USB_PID; no production identifier is provisioned."
#endif

static const USB_Descriptor_Device_t PROGMEM device = {
    .Header = {.Size = sizeof(USB_Descriptor_Device_t), .Type = DTYPE_Device},
    .USBSpecification = VERSION_BCD(2, 0, 0),
    .Class = CDC_CSCP_CDCClass,
    .SubClass = CDC_CSCP_NoSpecificSubclass,
    .Protocol = CDC_CSCP_NoSpecificProtocol,
    .Endpoint0Size = FIXED_CONTROL_ENDPOINT_SIZE,
    .VendorID = USB_VID,
    .ProductID = USB_PID,
    .ReleaseNumber = VERSION_BCD(0, 1, 0),
    .ManufacturerStrIndex = STRING_ID_MANUFACTURER,
    .ProductStrIndex = STRING_ID_PRODUCT,
    /* A jumper index is not a unique serial number. Provisioning is pending. */
    .SerialNumStrIndex = NO_DESCRIPTOR,
    .NumberOfConfigurations = FIXED_NUM_CONFIGURATIONS
};

static const talon_configuration_descriptor PROGMEM configuration = {
    .Config = {
        .Header = {.Size = sizeof(USB_Descriptor_Configuration_Header_t), .Type = DTYPE_Configuration},
        .TotalConfigurationSize = sizeof(talon_configuration_descriptor),
        .TotalInterfaces = 2,
        .ConfigurationNumber = 1,
        .ConfigurationStrIndex = NO_DESCRIPTOR,
        .ConfigAttributes = USB_CONFIG_ATTR_RESERVED | USB_CONFIG_ATTR_SELFPOWERED,
        /* Board power is external; 2mA declaration covers sensing/protection.
         * EE/PCB must measure VBUS current before a production USB release. */
        .MaxPowerConsumption = USB_CONFIG_POWER_MA(2)
    },
    .CDC_CCI_Interface = {
        .Header = {.Size = sizeof(USB_Descriptor_Interface_t), .Type = DTYPE_Interface},
        .InterfaceNumber = INTERFACE_ID_CDC_CCI,
        .AlternateSetting = 0,
        .TotalEndpoints = 1,
        .Class = CDC_CSCP_CDCClass,
        .SubClass = CDC_CSCP_ACMSubclass,
        .Protocol = CDC_CSCP_ATCommandProtocol,
        .InterfaceStrIndex = NO_DESCRIPTOR
    },
    .CDC_Functional_Header = {
        .Header = {.Size = sizeof(USB_CDC_Descriptor_FunctionalHeader_t), .Type = DTYPE_CSInterface},
        .Subtype = CDC_DSUBTYPE_CSInterface_Header,
        .CDCSpecification = VERSION_BCD(1, 1, 0)
    },
    .CDC_Functional_ACM = {
        .Header = {.Size = sizeof(USB_CDC_Descriptor_FunctionalACM_t), .Type = DTYPE_CSInterface},
        .Subtype = CDC_DSUBTYPE_CSInterface_ACM,
        .Capabilities = 0x06
    },
    .CDC_Functional_Union = {
        .Header = {.Size = sizeof(USB_CDC_Descriptor_FunctionalUnion_t), .Type = DTYPE_CSInterface},
        .Subtype = CDC_DSUBTYPE_CSInterface_Union,
        .MasterInterfaceNumber = INTERFACE_ID_CDC_CCI,
        .SlaveInterfaceNumber = INTERFACE_ID_CDC_DCI
    },
    .CDC_NotificationEndpoint = {
        .Header = {.Size = sizeof(USB_Descriptor_Endpoint_t), .Type = DTYPE_Endpoint},
        .EndpointAddress = CDC_NOTIFICATION_EPADDR,
        .Attributes = EP_TYPE_INTERRUPT | ENDPOINT_ATTR_NO_SYNC | ENDPOINT_USAGE_DATA,
        .EndpointSize = CDC_NOTIFICATION_EPSIZE,
        .PollingIntervalMS = 16
    },
    .CDC_DCI_Interface = {
        .Header = {.Size = sizeof(USB_Descriptor_Interface_t), .Type = DTYPE_Interface},
        .InterfaceNumber = INTERFACE_ID_CDC_DCI,
        .AlternateSetting = 0,
        .TotalEndpoints = 2,
        .Class = CDC_CSCP_CDCDataClass,
        .SubClass = CDC_CSCP_NoDataSubclass,
        .Protocol = CDC_CSCP_NoDataProtocol,
        .InterfaceStrIndex = NO_DESCRIPTOR
    },
    .CDC_DataOutEndpoint = {
        .Header = {.Size = sizeof(USB_Descriptor_Endpoint_t), .Type = DTYPE_Endpoint},
        .EndpointAddress = CDC_RX_EPADDR,
        .Attributes = EP_TYPE_BULK | ENDPOINT_ATTR_NO_SYNC | ENDPOINT_USAGE_DATA,
        .EndpointSize = CDC_TXRX_EPSIZE,
        .PollingIntervalMS = 0
    },
    .CDC_DataInEndpoint = {
        .Header = {.Size = sizeof(USB_Descriptor_Endpoint_t), .Type = DTYPE_Endpoint},
        .EndpointAddress = CDC_TX_EPADDR,
        .Attributes = EP_TYPE_BULK | ENDPOINT_ATTR_NO_SYNC | ENDPOINT_USAGE_DATA,
        .EndpointSize = CDC_TXRX_EPSIZE,
        .PollingIntervalMS = 0
    }
};

static const USB_Descriptor_String_t PROGMEM language = USB_STRING_DESCRIPTOR_ARRAY(LANGUAGE_ID_ENG);
static const USB_Descriptor_String_t PROGMEM manufacturer = USB_STRING_DESCRIPTOR(L"Falcon Test Systems");
#if defined(BENCH_PRIVATE_TEST)
static const USB_Descriptor_String_t PROGMEM product = USB_STRING_DESCRIPTOR(L"TalonPath-8 PRIVATE DIAG");
#else
static const USB_Descriptor_String_t PROGMEM product = USB_STRING_DESCRIPTOR(L"TalonPath-8 Diagnostic");
#endif

uint16_t CALLBACK_USB_GetDescriptor(uint16_t wValue, uint16_t wIndex,
                                    const void **const address)
{
    const uint8_t type = wValue >> 8;
    const uint8_t index = wValue & 0xffu;
    uint16_t size = NO_DESCRIPTOR;
    (void)wIndex;
    *address = NULL;
    if (type == DTYPE_Device) {
        *address = &device;
        size = sizeof(device);
    } else if (type == DTYPE_Configuration) {
        *address = &configuration;
        size = sizeof(configuration);
    } else if (type == DTYPE_String) {
        switch (index) {
        case STRING_ID_LANGUAGE: *address = &language; break;
        case STRING_ID_MANUFACTURER: *address = &manufacturer; break;
        case STRING_ID_PRODUCT: *address = &product; break;
        default: break;
        }
        if (*address != NULL) size = pgm_read_byte(*address);
    }
    return size;
}
