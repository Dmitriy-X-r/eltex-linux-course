#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <linux/netlink.h>

#define NETLINK_USER 31

#define REQUEST_MESSAGE "Hello"
#define REQUEST_SIZE (sizeof(REQUEST_MESSAGE))
#define MAX_PAYLOAD 1024

int main(void) {
    int sock_fd;
    int result = EXIT_FAILURE;
    ssize_t received_size;
    struct sockaddr_nl src_addr;
    struct sockaddr_nl dest_addr;
    struct nlmsghdr *request_nlh = NULL;
    struct nlmsghdr *response_nlh;
    struct iovec iov;
    struct msghdr msg;

    union {
        struct nlmsghdr alignment;
        char data[NLMSG_SPACE(MAX_PAYLOAD)];
    } response_buffer;

    sock_fd = socket(AF_NETLINK, SOCK_RAW, NETLINK_USER);

    if (sock_fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    memset(&src_addr, 0, sizeof(src_addr));
    src_addr.nl_family = AF_NETLINK;
    src_addr.nl_pid = (unsigned int)getpid();

    if (bind(sock_fd, (struct sockaddr *)&src_addr, sizeof(src_addr)) < 0) {
        perror("bind");
        goto cleanup;
    }

    memset(&dest_addr, 0, sizeof(dest_addr));
    dest_addr.nl_family = AF_NETLINK;
    dest_addr.nl_pid = 0;
    dest_addr.nl_groups = 0;

    request_nlh = calloc(1, NLMSG_SPACE(REQUEST_SIZE));

    if (!request_nlh) {
        perror("calloc");
        goto cleanup;
    }

    request_nlh->nlmsg_len = NLMSG_LENGTH(REQUEST_SIZE);
    request_nlh->nlmsg_pid = (unsigned int)getpid();
    request_nlh->nlmsg_flags = 0;

    memcpy(NLMSG_DATA(request_nlh), REQUEST_MESSAGE, REQUEST_SIZE);

    memset(&iov, 0, sizeof(iov));
    iov.iov_base = request_nlh;
    iov.iov_len = request_nlh->nlmsg_len;

    memset(&msg, 0, sizeof(msg));
    msg.msg_name = &dest_addr;
    msg.msg_namelen = sizeof(dest_addr);
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;

    printf("Sending message to kernel: %s\n", REQUEST_MESSAGE);

    if (sendmsg(sock_fd, &msg, 0) < 0) {
        perror("sendmsg");
        goto cleanup;
    }

    printf("Waiting for message from kernel...\n");

    memset(&response_buffer, 0, sizeof(response_buffer));
    memset(&src_addr, 0, sizeof(src_addr));
    memset(&iov, 0, sizeof(iov));
    memset(&msg, 0, sizeof(msg));

    iov.iov_base = response_buffer.data;
    iov.iov_len = sizeof(response_buffer.data);

    msg.msg_name = &src_addr;
    msg.msg_namelen = sizeof(src_addr);
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;

    received_size = recvmsg(sock_fd, &msg, 0);

    if (received_size < 0) {
        perror("recvmsg");
        goto cleanup;
    }

    if ((msg.msg_flags & MSG_TRUNC) != 0) {
        fprintf(stderr, "Received message was truncated\n");
        goto cleanup;
    }

    if (msg.msg_namelen < sizeof(src_addr) ||
        src_addr.nl_family != AF_NETLINK ||
        src_addr.nl_pid != 0) {
        fprintf(stderr, "Received message from an unexpected sender\n");
        goto cleanup;
    }

    if (received_size < NLMSG_HDRLEN) {
        fprintf(stderr, "Received message is shorter than Netlink header\n");
        goto cleanup;
    }

    response_nlh = (struct nlmsghdr *)response_buffer.data;

    if (response_nlh->nlmsg_len < NLMSG_HDRLEN || response_nlh->nlmsg_len > (size_t)received_size) {
        fprintf(stderr, "Invalid response Netlink header\n");
        goto cleanup;
    }

    {
        size_t payload_size =
            response_nlh->nlmsg_len - NLMSG_HDRLEN;

        if (payload_size == 0 || payload_size > MAX_PAYLOAD) {
            fprintf(stderr, "Invalid response payload size\n");
            goto cleanup;
        }

        
        const char *payload = (const char *)NLMSG_DATA(response_nlh);

        if (payload[payload_size - 1] != '\0') {
            fprintf(stderr, "Response is not a null-terminated string\n");
            goto cleanup;
        }

        printf("Received message payload: %s\n", payload);
    
    }

    size_t payload_size = NLMSG_PAYLOAD(response_nlh, 0);
    const char *payload = (const char *)NLMSG_DATA(response_nlh);

    if (payload[payload_size - 1] != '\0') {
        fprintf(stderr, "Response is not a null-terminated string\n");
        goto cleanup;
    }

    result = EXIT_SUCCESS;

cleanup:
    free(request_nlh);
    close(sock_fd);

    return result;
}
