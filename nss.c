/*
MIT License

Copyright (c) 2025 Aurelien Aptel <aurelien.aptel@gmail.com>

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#include <nss.h>
#include <netdb.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <stdio.h>
#include <arpa/inet.h>
#include <libvirt/libvirt.h>
#include <syslog.h>

#define ARRAY_SIZE(arr) (sizeof(arr) / sizeof(arr[0]))

#ifdef DEBUG
#define log_dbg(fmt, ...) do { syslog(LOG_DEBUG, "nss_libvirt: " # fmt, __VA_ARGS__); } while (0)
#else
#define log_dbg(...) do { } while (0)
#endif
#define log_err(fmt, ...) do { syslog(LOG_ERR, "nss_libvirt: " # fmt, __VA_ARGS__); } while (0)

int libvirt_get_ip(virConnectPtr conn, const char *hostname, char *ip, size_t buffer_size) {
    int ret = 0;
    virDomainPtr domain = NULL;
    virDomainInterfacePtr *ifaces = NULL;

    domain = virDomainLookupByName(conn, hostname);
    if (!domain) {
        log_err("domain <%s> not found", hostname);
        return 0;
    }

    unsigned int sources[] = {
        VIR_DOMAIN_INTERFACE_ADDRESSES_SRC_LEASE,
        VIR_DOMAIN_INTERFACE_ADDRESSES_SRC_AGENT,
        VIR_DOMAIN_INTERFACE_ADDRESSES_SRC_ARP
    };

    const char *source_names[] = {
        "DHCP lease",
        "guest agent",
        "ARP table"
    };

    for (int src_idx = 0; src_idx < ARRAY_SIZE(sources) && !ret; src_idx++) {
        int ifaces_count = virDomainInterfaceAddresses(domain, &ifaces, sources[src_idx], 0);
        if (ifaces_count < 0) {
            log_err("failed to get interface addresses from <%s> for domain <%s>",
                    source_names[src_idx], hostname);
            continue;
        }

        for (int i = 0; i < ifaces_count; i++) {
            if (ifaces[i] && ifaces[i]->naddrs > 0) {
                /* Get the first IP address from the first interface */
                virDomainIPAddressPtr ip_addr = &ifaces[i]->addrs[0];
                if (ip_addr && ip_addr->addr) {
                    strncpy(ip, ip_addr->addr, buffer_size - 1);
                    ip[buffer_size - 1] = 0;
                    ret = 1;
                    log_dbg("libvirt resolved name <%s> to <%s> using source %s",
                            hostname, ip_buffer, source_names[src_idx]);
                    goto free_ifaces;
                }
            }
        }

free_ifaces:
        if (ifaces) {
            for (int i = 0; i < ifaces_count; i++) {
                if (ifaces[i]) {
                    virDomainInterfaceFree(ifaces[i]);
                }
            }
            free(ifaces);
            ifaces = NULL;
        }
    }

    if (domain)
        virDomainFree(domain);

    return ret;
}


int libvirt_resolve_hostname(const char *hostname, char *ip_buffer, size_t buffer_size) {
    virConnectPtr conn = NULL;
    int ret = 0;

    log_dbg("resolving name via libvirt <%s>", hostname);
    conn = virConnectOpen(NULL);
    if (!conn) {
        log_dbg("failed to connect to libvirt");
        return 0;
    }

    ret = libvirt_get_ip(conn, hostname, ip_buffer, buffer_size);
    virConnectClose(conn);

    return ret;
}

int libvirt_reverse_resolve(const char *ip_address, char *hostname_buffer, size_t buffer_size) {
    virConnectPtr conn = NULL;
    virDomainPtr *domains = NULL;
    int num_domains = 0;
    int ret = 0;

    log_dbg("resolving ip via libvirt <%s>", hostname);
    conn = virConnectOpen(NULL);
    if (!conn) {
        log_dbg("failed to connect to libvirt");
        return 0;
    }

    num_domains = virConnectListAllDomains(conn, &domains, VIR_CONNECT_LIST_DOMAINS_ACTIVE);
    if (num_domains <= 0) {
        log_dbg("no active domains found");
        return 0;
    }

    for(int i = 0; i < num_domains; i++) {
        char ip_buffer[INET_ADDRSTRLEN];
        const char *name = virDomainGetName(domains[i]);
        if (!name)
            continue;
        if (libvirt_get_ip(conn, name, ip_buffer, sizeof(ip_buffer))) {
            if (strcmp(ip_buffer, ip_address) == 0) {
                strncpy(hostname_buffer, name, buffer_size - 1);
                hostname_buffer[buffer_size - 1] = 0;
                ret = 1;
                log_dbg("resolved ip via libvirt <%s> to <%s>", ip_address, hostname_buffer);
                break;
            }
        }
    }
    for(int i = 0; i < num_domains; i++)
        virDomainFree(domains[i]);

    free(domains);
    virConnectClose(conn);

    return ret;
}

static enum nss_status fill_hostent(struct hostent *result,
                                   char *buffer, size_t buflen,
                                   int *errnop, int *h_errnop,
                                   const char *name, const char *addr_str);

/*
 * Main hostname resolution function
 * This is called by gethostbyname() and similar functions
 */
enum nss_status _nss_libvirt_gethostbyname2_r(const char *name, int af,
                                            struct hostent *result,
                                            char *buffer, size_t buflen,
                                            int *errnop, int *h_errnop) {
    /* Only handle IPv4 for this example - extend for IPv6 if needed */
    if (af != AF_INET) {
        *h_errnop = HOST_NOT_FOUND;
        return NSS_STATUS_NOTFOUND;
    }

    char resolved_ip[INET_ADDRSTRLEN];

    if (!libvirt_resolve_hostname(name, resolved_ip, sizeof(resolved_ip))) {
        *h_errnop = HOST_NOT_FOUND;
        return NSS_STATUS_NOTFOUND;
    }

    /* Fill the result structure with the resolved data */
    return fill_hostent(result, buffer, buflen, errnop, h_errnop, name, resolved_ip);
}

/*
 * Legacy function for IPv4 only resolution
 * Calls the main function with AF_INET
 */
enum nss_status _nss_libvirt_gethostbyname_r(const char *name,
                                           struct hostent *result,
                                           char *buffer, size_t buflen,
                                           int *errnop, int *h_errnop) {
    return _nss_libvirt_gethostbyname2_r(name, AF_INET, result, buffer, buflen,
                                       errnop, h_errnop);
}

/*
 * Reverse DNS lookup function
 * This is called by gethostbyaddr() and similar functions
 */
enum nss_status _nss_libvirt_gethostbyaddr_r(const void *addr, socklen_t len,
                                           int af, struct hostent *result,
                                           char *buffer, size_t buflen,
                                           int *errnop, int *h_errnop) {
    if (af != AF_INET || len != sizeof(struct in_addr)) {
        *h_errnop = HOST_NOT_FOUND;
        return NSS_STATUS_NOTFOUND;
    }

    /* Convert binary address to string */
    char addr_str[INET_ADDRSTRLEN];
    if (!inet_ntop(AF_INET, addr, addr_str, sizeof(addr_str))) {
        *errnop = errno;
        return NSS_STATUS_UNAVAIL;
    }

    char resolved_hostname[256];

    if (!libvirt_reverse_resolve(addr_str, resolved_hostname, sizeof(resolved_hostname))) {
        *h_errnop = HOST_NOT_FOUND;
        return NSS_STATUS_NOTFOUND;
    }

    return fill_hostent(result, buffer, buflen, errnop, h_errnop,
                       resolved_hostname, addr_str);
}

/*
 * Helper function to fill the hostent structure
 * This handles the complex buffer management required by NSS
 */
static enum nss_status fill_hostent(struct hostent *result,
                                   char *buffer, size_t buflen,
                                   int *errnop, int *h_errnop,
                                   const char *name, const char *addr_str) {
    struct in_addr addr;
    char *p = buffer;
    size_t remaining = buflen;
    size_t name_len = strlen(name) + 1;
    size_t needed;

    /* Parse the IP address */
    if (inet_pton(AF_INET, addr_str, &addr) != 1) {
        *errnop = EINVAL;
        return NSS_STATUS_UNAVAIL;
    }

    /* Calculate total space needed */
    needed = name_len +                    /* hostname */
             sizeof(char*) * 2 +           /* aliases array (NULL terminated) */
             sizeof(char*) * 2 +           /* addr_list array (NULL terminated) */
             sizeof(struct in_addr);       /* the actual address */

    if (needed > remaining) {
        *errnop = ERANGE;
        return NSS_STATUS_TRYAGAIN;
    }

    /* Store hostname */
    memcpy(p, name, name_len);
    result->h_name = p;
    p += name_len;
    remaining -= name_len;

    /* Set up aliases (empty) */
    result->h_aliases = (char**)p;
    *((char**)p) = NULL;
    p += sizeof(char*);
    remaining -= sizeof(char*);

    /* Set address family and length */
    result->h_addrtype = AF_INET;
    result->h_length = sizeof(struct in_addr);

    /* Store the address */
    memcpy(p, &addr, sizeof(struct in_addr));
    char *addr_ptr = p;
    p += sizeof(struct in_addr);
    remaining -= sizeof(struct in_addr);

    /* Set up address list */
    result->h_addr_list = (char**)p;
    *((char**)p) = addr_ptr;
    p += sizeof(char*);
    *((char**)p) = NULL;

    return NSS_STATUS_SUCCESS;
}
