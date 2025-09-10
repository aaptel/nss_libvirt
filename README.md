nss_libvirt
===========

This is a small NSS plugin that allows you to automatically resolve VM
names to IPs.

Under the hood it's using the same API as `virsh domifaddr $name`, but
it will be built-in your system.  With this you can do `ssh $vm_name`
and it will just work.

It is a bit of a hack but it is working.
Use at your own risk.

Installation
============

Depends on the libvirt-dev package of your system.

```
$ make
gcc -Wall -shared -fPIC  nss.c -lvirt -o libnss_libvirt.so
$ make install
sudo cp libnss_libvirt.so /lib/x86_64-linux-gnu/libnss_libvirt.so.2
sudo ldconfig
```

Edit /etc/nsswitch.conf, add libvirt at the end of the hosts line.
