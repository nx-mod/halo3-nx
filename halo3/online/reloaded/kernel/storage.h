// Only what the files of ../online use of Halo 3 Reloaded's own header. Implemented in halo3/online/host.c.
#pragma once
unsigned int port_storage_data_read(const char *name, void *buffer, unsigned int capacity, unsigned int *size);
unsigned int port_storage_data_write(const char *name, const void *data, unsigned int size);
unsigned int port_storage_data_set_aside(const char *name);
unsigned int port_storage_data_remove(const char *name);
unsigned int port_storage_data_lock(const char *name);
