libnss_libvirt.so: nss.c
	gcc -Wall -shared -fPIC $(CFLAGS) $^ -lvirt -o $@ 

clean:
	rm -f libnss_libvirt.so

install: libnss_libvirt.so
	sudo cp libnss_libvirt.so /lib/x86_64-linux-gnu/libnss_libvirt.so.2
	sudo ldconfig

uninstall:
	sudo rm /lib/x86_64-linux-gnu/libnss_libvirt.so.2
	sudo ldconfig
