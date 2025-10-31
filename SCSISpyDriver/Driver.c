#include <ntddk.h>
#include <ntddscsi.h>
#include <srb.h>
#include "iocode.h"

typedef struct _DEVEXT {
    PDEVICE_OBJECT LowerDevice;
    PDEVICE_OBJECT Self;
	KSPIN_LOCK Lock;
    UCHAR Cdb[16];
    UCHAR CdbLength;
} DEVEXT, * PDEVEXT;

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath);
NTSTATUS MyAddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT PhysicalDeviceObject);
NTSTATUS MyDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp);
NTSTATUS MyDispatchPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp);
VOID MyDriverUnload(PDRIVER_OBJECT DriverObject);

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath) {
    DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL, "SCSISpy DriverEntry");
    UNREFERENCED_PARAMETER(RegistryPath);
    DriverObject->DriverExtension->AddDevice = MyAddDevice;
    for (int i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) DriverObject->MajorFunction[i] = MyDispatch;
    DriverObject->MajorFunction[IRP_MJ_PNP] = MyDispatchPnp;
    DriverObject->DriverUnload = MyDriverUnload;
    return STATUS_SUCCESS;
}

NTSTATUS MyAddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT PhysicalDeviceObject) {
    DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL, "SCSISpy DeviceAdd");
    PDEVICE_OBJECT DeviceObject;
    UNICODE_STRING driverName = RTL_CONSTANT_STRING(L"\\Device\\SCSISpy");
    NTSTATUS status = IoCreateDevice(DriverObject, sizeof(DEVEXT), &driverName, FILE_DEVICE_UNKNOWN, 0, FALSE, &DeviceObject);
    if (!NT_SUCCESS(status)) return status;
    DeviceObject->Flags |= DO_DIRECT_IO;
    PDEVEXT ext = (PDEVEXT)DeviceObject->DeviceExtension;
    RtlZeroMemory(ext, sizeof(DEVEXT));
    ext->Self = DeviceObject;
    ext->LowerDevice = IoAttachDeviceToDeviceStack(DeviceObject, PhysicalDeviceObject);
	KeInitializeSpinLock(&ext->Lock);


    UNICODE_STRING symlinkName = RTL_CONSTANT_STRING(L"\\??\\SCSISpy");

    status = IoCreateSymbolicLink(&symlinkName, &driverName);

    if (ext->LowerDevice == NULL) {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL, "NoSuchDevice error, somehow?");
        IoDeleteDevice(DeviceObject);
        return STATUS_NO_SUCH_DEVICE;
    }

    if(!NT_SUCCESS(status)) {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL, "Epic status fail!");
        IoDetachDevice(ext->LowerDevice);
        IoDeleteDevice(DeviceObject);
        return status;
	}

    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static VOID PrintCdb(const UCHAR* cdb, UCHAR len) {
    DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL, "cdb:");
    for (UCHAR i = 0; i < len; i++) {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL, " %02X", cdb[i]);
    }
    DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL, "\n");
}


NTSTATUS MyDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp) {
    PDEVEXT ext = (PDEVEXT)DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION stack = IoGetCurrentIrpStackLocation(Irp);
    DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL, "got irp code %hhu\n", stack->MajorFunction);
    if (stack->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL) {

        PSCSI_REQUEST_BLOCK srb = stack->Parameters.Scsi.Srb;

        if (srb) {
            DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL, "srb function: %c\n", srb->Function);
            if (srb->Function == SRB_FUNCTION_EXECUTE_SCSI) {
                DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL, "Got SRB_FUNCTION_EXECUTE_SCSI\n");
                PrintCdb(srb->Cdb, srb->CdbLength);
                KIRQL oldIrql;
                KeAcquireSpinLock(&ext->Lock, &oldIrql);
                ext->CdbLength = srb->CdbLength;
                RtlCopyMemory(ext->Cdb, srb->Cdb, srb->CdbLength);
                KeReleaseSpinLock(&ext->Lock, oldIrql);
            }
        }
    }
    else if (stack->MajorFunction == IRP_MJ_DEVICE_CONTROL) {
		ULONG code = stack->Parameters.DeviceIoControl.IoControlCode;
        if (code == IOCTL_SCSISPY_GETCDB) {
            PVOID userBuffer = Irp->AssociatedIrp.SystemBuffer;
            ULONG outBufLength = stack->Parameters.DeviceIoControl.OutputBufferLength;
            ULONG bytesToCopy = 0;

            KIRQL oldIrql;
            KeAcquireSpinLock(&ext->Lock, &oldIrql);
            if (outBufLength >= ext->CdbLength && ext->CdbLength > 0) {
                RtlCopyMemory(userBuffer, ext->Cdb, ext->CdbLength);
                bytesToCopy = ext->CdbLength;
                ext->CdbLength = 0;
            }
            KeReleaseSpinLock(&ext->Lock, oldIrql);

            Irp->IoStatus.Status = STATUS_SUCCESS;
            Irp->IoStatus.Information = bytesToCopy;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return STATUS_SUCCESS;
        }
    }

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(ext->LowerDevice, Irp);
}

NTSTATUS MyDispatchPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp) {
    PDEVEXT ext = (PDEVEXT)DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION stack = IoGetCurrentIrpStackLocation(Irp);
    switch (stack->MinorFunction) {
    case IRP_MN_START_DEVICE:
        IoCopyCurrentIrpStackLocationToNext(Irp);
        IoCallDriver(ext->LowerDevice, Irp);
        return STATUS_SUCCESS;
    case IRP_MN_REMOVE_DEVICE:
        IoSkipCurrentIrpStackLocation(Irp);
        IoCallDriver(ext->LowerDevice, Irp);
        IoDetachDevice(ext->LowerDevice);
        IoDeleteDevice(DeviceObject);
        return STATUS_SUCCESS;
    default:
        IoSkipCurrentIrpStackLocation(Irp);
        return IoCallDriver(ext->LowerDevice, Irp);
    }
}

VOID MyDriverUnload(PDRIVER_OBJECT DriverObject) {
    UNREFERENCED_PARAMETER(DriverObject);
}
