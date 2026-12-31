/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Darling developers
 */

// xpc_shmem_create() shares a region with the access that the caller has to it. A view that the
// caller can only read is shared read-only instead of being refused, and it still shows what is
// written through a writable mapping of the same memory.

#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <stdint.h>
#include <stdio.h>
#include <xpc/xpc.h>

#define CHECK(condition) do { \
	if (!(condition)) { \
		fprintf(stderr, "line %d: %s\n", __LINE__, #condition); \
		return 1; \
	} \
} while (0)

static vm_prot_t protectionOf(const void* address)
{
	mach_vm_address_t location = (uintptr_t)address;
	mach_vm_size_t size = 0;
	vm_region_basic_info_data_64_t info = {0};
	mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
	mach_port_t name = MACH_PORT_NULL;
	kern_return_t status = mach_vm_region(mach_task_self(), &location, &size, VM_REGION_BASIC_INFO_64,
	                                      (vm_region_info_t)&info, &count, &name);
	return status == KERN_SUCCESS ? info.protection : VM_PROT_NONE;
}

int main(void)
{
	const mach_vm_size_t length = 2 * vm_page_size;
	mach_vm_address_t address = 0, view = 0;
	vm_prot_t current = VM_PROT_NONE, maximum = VM_PROT_NONE;
	CHECK(mach_vm_allocate(mach_task_self(), &address, length, VM_FLAGS_ANYWHERE) == KERN_SUCCESS);
	uint8_t* source = (uint8_t*)(uintptr_t)address;
	source[5] = 41;

	// A second mapping of the same memory that can only be read, now and later.
	CHECK(mach_vm_remap(mach_task_self(), &view, length, 0, VM_FLAGS_ANYWHERE, mach_task_self(), address, FALSE,
	                    &current, &maximum, VM_INHERIT_NONE) == KERN_SUCCESS);
	CHECK(mach_vm_protect(mach_task_self(), view, length, TRUE, VM_PROT_READ) == KERN_SUCCESS);

	void* mapped = NULL;
	xpc_object_t readonly = xpc_shmem_create((void*)(uintptr_t)view, length);
	CHECK(readonly && xpc_get_type(readonly) == XPC_TYPE_SHMEM);
	CHECK(xpc_shmem_map(readonly, &mapped) == length && mapped);
	CHECK(protectionOf(mapped) == VM_PROT_READ);
	CHECK(((const uint8_t*)mapped)[5] == 41);
	source[5] = 52;
	CHECK(((const uint8_t*)mapped)[5] == 52);
	CHECK(mach_vm_protect(mach_task_self(), (uintptr_t)mapped, length, FALSE, VM_PROT_READ | VM_PROT_WRITE) != KERN_SUCCESS);
	mach_vm_deallocate(mach_task_self(), (uintptr_t)mapped, length);
	xpc_release(readonly);

	// A region that the caller can write is still shared writable.
	xpc_object_t writable = xpc_shmem_create(source, length);
	CHECK(writable && xpc_shmem_map(writable, &mapped) == length && mapped);
	CHECK(protectionOf(mapped) == (VM_PROT_READ | VM_PROT_WRITE));
	((uint8_t*)mapped)[5] = 73;
	CHECK(source[5] == 73);
	mach_vm_deallocate(mach_task_self(), (uintptr_t)mapped, length);
	xpc_release(writable);

	mach_vm_deallocate(mach_task_self(), view, length);
	mach_vm_deallocate(mach_task_self(), address, length);
	puts("PASS XPC shared memory of a read-only region");
	return 0;
}
