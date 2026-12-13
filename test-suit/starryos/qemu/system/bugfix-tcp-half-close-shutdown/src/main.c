#define _GNU_SOURCE

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

static int failures;

static void check(int condition, const char *message)
{
    if (condition) {
        printf("PASS: %s\n", message);
    } else {
        printf("FAIL: %s (errno=%d: %s)\n", message, errno, strerror(errno));
        ++failures;
    }
}

static volatile sig_atomic_t pipes;

static void count_sigpipe(int signo)
{
    if (signo == SIGPIPE)
        ++pipes;
}

static int set_linger(int fd, int enabled, int seconds)
{
    struct linger value = { enabled, seconds };
    return syscall(SYS_setsockopt, fd, SOL_SOCKET, SO_LINGER, &value, sizeof(value));
}

static int has_linger(int fd, int enabled, int seconds)
{
    struct linger value = { -1, -1 };
    socklen_t len = sizeof(value);
    return syscall(SYS_getsockopt, fd, SOL_SOCKET, SO_LINGER, &value, &len) == 0 &&
           len == sizeof(value) && value.l_onoff == enabled && value.l_linger == seconds;
}

static void check_linger(int listener, const struct sockaddr_in *address)
{
    struct linger invalid = { 1, 1 };
    check(set_linger(listener, 7, 3) == 0 && has_linger(listener, 1, 3),
          "SO_LINGER normalizes l_onoff and preserves seconds");
    check(syscall(SYS_setsockopt, listener, SOL_SOCKET, SO_LINGER, &invalid,
                  sizeof(invalid) - 1) < 0 && errno == EINVAL && has_linger(listener, 1, 3),
          "short linger option fails without changing the socket");
    check(set_linger(listener, 0, 9) == 0 && has_linger(listener, 0, 3),
          "disabling linger preserves the previous timeout");
    check(set_linger(listener, 1, 0) == 0, "request abortive close");
    int client = socket(AF_INET, SOCK_STREAM, 0);
    if (client < 0 || connect(client, (const struct sockaddr *)address, sizeof(*address))) {
        check(0, "connect linger client");
        if (client >= 0)
            close(client);
        return;
    }
    int peer = accept(listener, NULL, NULL);
    check(peer >= 0 && has_linger(peer, 1, 0), "accepted socket inherits zero linger");
    if (peer < 0) {
        close(client);
        return;
    }
    int copy = dup(peer);
    close(peer);
    char byte;
    struct pollfd event = { .fd = client, .events = POLLIN };
    int queued = copy >= 0 && send(copy, "x", 1, 0) == 1 &&
                 poll(&event, 1, 3000) == 1 &&
                 recv(client, &byte, 1, MSG_PEEK) == 1 && byte == 'x';
    check(queued, "a duplicate keeps the connection alive and queues a byte");
    if (copy >= 0)
        close(copy);
    if (queued) {
        check(read(client, &byte, 1) == 1 && byte == 'x', "drain buffered data before reset");
        int ready = poll(&event, 1, 3000);
        check(ready == 1 && recv(client, &byte, 1, MSG_DONTWAIT) < 0 && errno == ECONNRESET,
              "zero linger resets the peer on final close");
        check(recv(client, &byte, 1, MSG_DONTWAIT) == 0, "reset is consumed once, then EOF");
        signal(SIGPIPE, count_sigpipe);
        check(send(client, "y", 1, MSG_NOSIGNAL) < 0 && errno == EPIPE && !pipes,
              "MSG_NOSIGNAL suppresses SIGPIPE after reset");
        check(write(client, "z", 1) < 0 && errno == EPIPE && pipes == 1,
              "ordinary write reports EPIPE and delivers SIGPIPE");
    }
    close(client);
}

/* An XML-RPC response uses separate writes for the headers and body. The
 * server immediately shuts down the write side and closes the connection. */
static void check_shutdown_reply(int listener, const struct sockaddr_in *address)
{
    int client = socket(AF_INET, SOCK_STREAM, 0);
    if (client < 0 || connect(client, (const struct sockaddr *)address, sizeof(*address))) {
        check(0, "connect shutdown reply client");
        if (client >= 0)
            close(client);
        return;
    }
    int peer = accept(listener, NULL, NULL);
    int sent = peer >= 0 && send(peer, "header", 6, MSG_NOSIGNAL) == 6 &&
               send(peer, "body", 4, MSG_NOSIGNAL) == 4 && shutdown(peer, SHUT_WR) == 0;
    if (peer >= 0)
        close(peer);
    char reply[10];
    size_t offset = 0;
    struct pollfd readable = { .fd = client, .events = POLLIN };
    while (sent && offset < sizeof(reply) && poll(&readable, 1, 3000) == 1) {
        ssize_t n = recv(client, reply + offset, sizeof(reply) - offset, MSG_DONTWAIT);
        if (n <= 0)
            break;
        offset += (size_t)n;
    }
    check(offset == sizeof(reply) && !memcmp(reply, "headerbody", sizeof(reply)),
          "SHUT_WR dispatches both response fragments before abortive close");
    close(client);
}

int main(void)
{
    static const char reply[] = "half-close reply";
    struct sockaddr_in address = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = htonl(INADDR_LOOPBACK),
    };
    socklen_t address_length = sizeof(address);
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    check(listener >= 0, "create TCP listener");
    if (listener < 0) {
        return 1;
    }

    int setup_ok = bind(listener, (struct sockaddr *)&address, sizeof(address)) == 0;
    check(setup_ok, "bind TCP listener to loopback");
    setup_ok = setup_ok
        && getsockname(listener, (struct sockaddr *)&address, &address_length) == 0;
    check(setup_ok, "obtain the ephemeral listener port");
    setup_ok = setup_ok && listen(listener, 1) == 0;
    check(setup_ok, "listen for the half-close client");
    if (!setup_ok) {
        close(listener);
        return 1;
    }

    int client = socket(AF_INET, SOCK_STREAM, 0);
    check(client >= 0, "create TCP client");
    if (client < 0) {
        close(listener);
        return 1;
    }

    int connected = connect(client, (struct sockaddr *)&address, sizeof(address)) == 0;
    check(connected, "connect TCP client");
    if (!connected) {
        close(client);
        close(listener);
        return 1;
    }
    int peer = accept(listener, NULL, NULL);
    check(peer >= 0, "accept TCP client");
    check_linger(listener, &address);
    check_shutdown_reply(listener, &address);
    /* A shutdown probe can complete its handshake while the server exits. */
    int probe = socket(AF_INET, SOCK_STREAM, 0);
    struct pollfd pending = { .fd = listener, .events = POLLIN };
    int waiting = probe >= 0 &&
                  connect(probe, (struct sockaddr *)&address, sizeof(address)) == 0 &&
                  poll(&pending, 1, 3000) == 1 && (pending.revents & POLLIN);
    check(waiting, "probe reaches the accept queue before listener close");
    close(listener);
    if (waiting) {
        char byte;
        struct pollfd probe_poll = { .fd = probe, .events = POLLIN };
        check(poll(&probe_poll, 1, 3000) == 1 &&
                  recv(probe, &byte, 1, MSG_DONTWAIT) < 0 && errno == ECONNRESET,
              "closing a listener resets its unaccepted probe");
    }
    if (probe >= 0)
        close(probe);
    if (peer < 0) {
        close(client);
        return 1;
    }

    check(shutdown(client, SHUT_WR) == 0, "shutdown the client write side");
    check(send(peer, reply, sizeof(reply) - 1, 0) == (ssize_t)(sizeof(reply) - 1),
          "send a reply after the client half-close");

    struct pollfd client_poll = {
        .fd = client,
        .events = POLLIN,
    };
    int ready = poll(&client_poll, 1, 3000);
    check(ready == 1 && (client_poll.revents & POLLIN) != 0,
          "poll wakes for the reply after shutdown(SHUT_WR)");

    if (ready == 1 && (client_poll.revents & POLLIN) != 0) {
        char received[sizeof(reply)] = { 0 };
        ssize_t length = recv(client, received, sizeof(received) - 1, 0);
        check(length == (ssize_t)(sizeof(reply) - 1)
                  && memcmp(received, reply, sizeof(reply) - 1) == 0,
              "receive the reply after shutdown(SHUT_WR)");
    }

    close(peer);
    close(client);
    if (failures == 0) {
        printf("TEST PASSED\n");
        return 0;
    }
    printf("TEST FAILED: %d checks\n", failures);
    return 1;
}
