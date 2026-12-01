#include <stdio.h>\r\n#include <stdlib.h>\r\n#include <string.h>\r\n#include <errno.h>\r\n#include <limits.h>\r\n#include <stdint.h>\r\n#include <unistd.h>
#include <stdbool.h> 
#include <alsa/asoundlib.h>
#include <alsa/pcm_external.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/mman.h>

#define MIN_REQUEST_LENGTH 5

#define REQUEST_CODE_CLOSE 0
#define REQUEST_CODE_START 1
#define REQUEST_CODE_STOP 2
#define REQUEST_CODE_PAUSE 3
#define REQUEST_CODE_PREPARE 4
#define REQUEST_CODE_WRITE 5
#define REQUEST_CODE_DRAIN 6
#define REQUEST_CODE_POINTER 7

#define DATA_TYPE_U8 0
#define DATA_TYPE_S16LE 1
#define DATA_TYPE_S16BE 2
#define DATA_TYPE_FLOATLE 3
#define DATA_TYPE_FLOATBE 4

#define ARRAY_SIZE(arr) (sizeof(arr) / sizeof(arr[0]))

typedef struct snd_pcm_android_aserver {
    snd_pcm_ioplug_t io;
    int fd;
    int frame_bytes;
    unsigned int position;
    void* buffer;
    int buffer_size;
    bool use_shm;
} snd_pcm_android_aserver_t;

static int android_aserver_recv_fd(int fd) {
    char status = 0;
    struct iovec iov = {.iov_base = &status, .iov_len = sizeof(status)};
    union {
        struct cmsghdr alignment;
        unsigned char bytes[CMSG_SPACE(sizeof(int))];
    } control;
    memset(&control, 0, sizeof(control));
    struct msghdr message;
    memset(&message, 0, sizeof(message));
    message.msg_iov = &iov;
    message.msg_iovlen = 1;
    message.msg_control = control.bytes;
    message.msg_controllen = sizeof(control.bytes);

    ssize_t received;
    do {
        received = recvmsg(fd, &message, 0);
    } while (received < 0 && errno == EINTR);
    if (received != 1 || (message.msg_flags & MSG_CTRUNC)) return -1;

    int received_fd = -1;
    for (struct cmsghdr* cmsg = CMSG_FIRSTHDR(&message); cmsg;
         cmsg = CMSG_NXTHDR(&message, cmsg)) {
        if (cmsg->cmsg_level != SOL_SOCKET || cmsg->cmsg_type != SCM_RIGHTS ||
            cmsg->cmsg_len < CMSG_LEN(sizeof(int))) continue;
        size_t count = (cmsg->cmsg_len - CMSG_LEN(0)) / sizeof(int);
        int* descriptors = (int*)CMSG_DATA(cmsg);
        for (size_t i = 0; i < count; ++i) {
            if (received_fd < 0) received_fd = descriptors[i];
            else close(descriptors[i]);
        }
    }
    return received_fd;
}

static int android_aserver_close(snd_pcm_ioplug_t* io) {
    snd_pcm_android_aserver_t* android_aserver = io->private_data;
    if (!android_aserver) return 0;
        
    if (android_aserver->fd >= 0) {
        int request_length = 0;
        char request_data[MIN_REQUEST_LENGTH];
        request_data[0] = REQUEST_CODE_CLOSE;
        memcpy(request_data + 1, &request_length, 4);
    
        write(android_aserver->fd, &request_data, MIN_REQUEST_LENGTH);
        close(android_aserver->fd);
    }
    
    if (android_aserver->buffer_size > 0) {
        munmap(android_aserver->buffer, android_aserver->buffer_size);
        android_aserver->buffer_size = 0;
    }
    
    free(android_aserver);
    return 0;
}

static int android_aserver_start(snd_pcm_ioplug_t* io) {
    snd_pcm_android_aserver_t* android_aserver = io->private_data;
    
    int request_length = 0;
    char request_data[MIN_REQUEST_LENGTH];
    request_data[0] = REQUEST_CODE_START;
    memcpy(request_data + 1, &request_length, 4);
    
    int res = write(android_aserver->fd, &request_data, MIN_REQUEST_LENGTH);
    if (res < 0) return -EINVAL;
    
    return 0;
}

static int android_aserver_stop(snd_pcm_ioplug_t* io) {
    snd_pcm_android_aserver_t* android_aserver = io->private_data;

    int request_length = 0;
    char request_data[MIN_REQUEST_LENGTH];
    request_data[0] = REQUEST_CODE_STOP;
    memcpy(request_data + 1, &request_length, 4);
    
    int res = write(android_aserver->fd, &request_data, MIN_REQUEST_LENGTH);
    if (res < 0) return -EINVAL;
    
    return 0;
}

static int android_aserver_pause(snd_pcm_ioplug_t* io, int enable) {
    snd_pcm_android_aserver_t* android_aserver = io->private_data;

    int request_length = 0;
    char request_data[MIN_REQUEST_LENGTH];
    request_data[0] = REQUEST_CODE_PAUSE;
    memcpy(request_data + 1, &request_length, 4);
    
    int res = write(android_aserver->fd, &request_data, MIN_REQUEST_LENGTH);
    if (res < 0) return -EINVAL;
    
    return 0;
}

static int android_aserver_prepare(snd_pcm_ioplug_t* io) {
    snd_pcm_android_aserver_t* server = io->private_data;
    int physical_width = snd_pcm_format_physical_width(io->format);
    if (physical_width <= 0 || io->channels <= 0 ||
        physical_width > INT_MAX / io->channels) return -EINVAL;
    int frame_bytes = (physical_width * io->channels) / 8;
    if (frame_bytes <= 0 || io->buffer_size == 0 ||
        io->buffer_size > (snd_pcm_uframes_t)(INT_MAX / frame_bytes)) return -EINVAL;

    server->frame_bytes = frame_bytes;
    server->position = 0;
    char data_type;
    switch (io->format) {
        case SND_PCM_FORMAT_U8: data_type = DATA_TYPE_U8; break;
        case SND_PCM_FORMAT_S16_LE: data_type = DATA_TYPE_S16LE; break;
        case SND_PCM_FORMAT_S16_BE: data_type = DATA_TYPE_S16BE; break;
        case SND_PCM_FORMAT_FLOAT_LE: data_type = DATA_TYPE_FLOATLE; break;
        case SND_PCM_FORMAT_FLOAT_BE: data_type = DATA_TYPE_FLOATBE; break;
        default: return -EINVAL;
    }

    android_aserver_release_shm(server);
    char channels = (char)io->channels;
    int request_length = 10;
    char request_data[MIN_REQUEST_LENGTH + 10];
    request_data[0] = REQUEST_CODE_PREPARE;
    memcpy(request_data + 1, &request_length, 4);
    memcpy(request_data + 5, &channels, 1);
    memcpy(request_data + 6, &data_type, 1);
    memcpy(request_data + 7, &io->rate, 4);
    memcpy(request_data + 11, &io->buffer_size, 4);

    int result = android_aserver_write_full(server->fd, request_data, sizeof(request_data));
    if (result < 0) return result;

    if (server->use_shm) {
        int descriptor = android_aserver_recv_fd(server->fd);
        if (descriptor >= 0) {
            size_t bytes = (size_t)io->buffer_size * (size_t)frame_bytes;
            void* mapping = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, descriptor, 0);
            close(descriptor);
            if (mapping != MAP_FAILED) {
                server->buffer = mapping;
                server->buffer_size = (int)bytes;
                server->use_shm = true;
            }
        }
    }
    return 0;
}

static snd_pcm_sframes_t android_aserver_pointer(snd_pcm_ioplug_t* io) {
    snd_pcm_android_aserver_t* android_aserver = io->private_data;

    int request_length = 0;
    char request_data[MIN_REQUEST_LENGTH];
    request_data[0] = REQUEST_CODE_POINTER;
    memcpy(request_data + 1, &request_length, 4);
    
    int res = write(android_aserver->fd, &request_data, MIN_REQUEST_LENGTH);
    if (res < 0) return android_aserver->position;
    
    int position;
    res = read(android_aserver->fd, &position, 4);
    if (res != 4) return android_aserver->position;
    
    android_aserver->position = position;
    return android_aserver->position;
}

static snd_pcm_sframes_t android_aserver_pointer(snd_pcm_ioplug_t* io) {
    snd_pcm_android_aserver_t* server = io->private_data;
    int request_length = 0;
    char request_data[MIN_REQUEST_LENGTH];
    request_data[0] = REQUEST_CODE_POINTER;
    memcpy(request_data + 1, &request_length, 4);
    if (android_aserver_write_full(server->fd, request_data, sizeof(request_data)) < 0)
        return server->position;

    int position;
    if (android_aserver_read_full(server->fd, &position, sizeof(position)) < 0)
        return server->position;
    server->position = (unsigned int)position;
    return server->position;
}

static snd_pcm_sframes_t android_aserver_transfer(snd_pcm_ioplug_t* io, const snd_pcm_channel_area_t* areas, snd_pcm_uframes_t offset, snd_pcm_uframes_t size) {
    snd_pcm_android_aserver_t* android_aserver = io->private_data;

    char* data = (char*)areas->addr + (areas->first + areas->step * offset) / 8;

    int request_length = size * android_aserver->frame_bytes;
    char request_data[MIN_REQUEST_LENGTH];
    request_data[0] = REQUEST_CODE_WRITE;
    memcpy(request_data + 1, &request_length, 4);
    
    if (android_aserver->use_shm) memcpy(android_aserver->buffer, data, request_length);
    
    int res = write(android_aserver->fd, &request_data, MIN_REQUEST_LENGTH);
    if (res < 0) return 0;
    
    if (!android_aserver->use_shm) {
        res = write(android_aserver->fd, data, request_length);
        if (res < 0) return 0;
    }
    
    return size;
}

static snd_pcm_sframes_t android_aserver_transfer(snd_pcm_ioplug_t* io,
        const snd_pcm_channel_area_t* areas, snd_pcm_uframes_t offset,
        snd_pcm_uframes_t size) {
    snd_pcm_android_aserver_t* server = io->private_data;
    if (!areas || !areas->addr || server->frame_bytes <= 0 ||
        size > (snd_pcm_uframes_t)(INT_MAX / server->frame_bytes)) return -EINVAL;
    if (areas->step != (unsigned int)(server->frame_bytes * 8) ||
        areas->first % 8 != 0) return -EINVAL;

    size_t byte_count = (size_t)size * (size_t)server->frame_bytes;
    if (byte_count > INT_MAX) return -EINVAL;
    size_t byte_offset = (size_t)areas->first / 8;
    if (offset > (SIZE_MAX - byte_offset) / (size_t)server->frame_bytes) return -EINVAL;
    byte_offset += (size_t)offset * (size_t)server->frame_bytes;
    const char* data = (const char*)areas->addr + byte_offset;

    if (server->use_shm) {
        if (!server->buffer || server->buffer == MAP_FAILED ||
            byte_count > (size_t)server->buffer_size) {
            android_aserver_release_shm(server);
        } else if (byte_count > 0) {
            memcpy(server->buffer, data, byte_count);
        }
    }

    int request_length = (int)byte_count;
    char request_data[MIN_REQUEST_LENGTH];
    request_data[0] = REQUEST_CODE_WRITE;
    memcpy(request_data + 1, &request_length, 4);
    int result = android_aserver_write_full(server->fd, request_data, sizeof(request_data));
    if (result < 0) return result;
    if (!server->use_shm && byte_count > 0) {
        result = android_aserver_write_full(server->fd, data, byte_count);
        if (result < 0) return result;
    }
    return (snd_pcm_sframes_t)size;
}

static int android_aserver_drain(snd_pcm_ioplug_t* io) {
    snd_pcm_android_aserver_t* android_aserver = io->private_data;

    int request_length = 0;
    char request_data[MIN_REQUEST_LENGTH];
    request_data[0] = REQUEST_CODE_DRAIN;
    memcpy(request_data + 1, &request_length, 4);
    
    int res = write(android_aserver->fd, &request_data, MIN_REQUEST_LENGTH);
    if (res < 0) return -EINVAL;
    
    return 0;
}

static int android_aserver_set_hw_constraint(snd_pcm_ioplug_t* io) {    
    static const unsigned int access_list[] = {SND_PCM_ACCESS_RW_INTERLEAVED};
    static const unsigned int format_list[] = {SND_PCM_FORMAT_U8, SND_PCM_FORMAT_S16_LE, SND_PCM_FORMAT_S16_BE, SND_PCM_FORMAT_FLOAT_LE, SND_PCM_FORMAT_FLOAT_BE};
    int err;

    err = snd_pcm_ioplug_set_param_list(io, SND_PCM_IOPLUG_HW_ACCESS, ARRAY_SIZE(access_list), access_list);
    if (err < 0) return err;

    err = snd_pcm_ioplug_set_param_list(io, SND_PCM_IOPLUG_HW_FORMAT, ARRAY_SIZE(format_list), format_list);
    if (err < 0) return err;

    err = snd_pcm_ioplug_set_param_minmax(io, SND_PCM_IOPLUG_HW_CHANNELS, 1, 2);
    if (err < 0) return err;

    err = snd_pcm_ioplug_set_param_minmax(io, SND_PCM_IOPLUG_HW_RATE, 8000, 48000);
    if (err < 0) return err;
    
    err = snd_pcm_ioplug_set_param_minmax(io, SND_PCM_IOPLUG_HW_PERIOD_BYTES, 64, 64 * 1024);
    if (err < 0) return err;

    err = snd_pcm_ioplug_set_param_minmax(io, SND_PCM_IOPLUG_HW_PERIODS, 2, 64);
    if (err < 0) return err;    
    return 0;
}

static snd_pcm_ioplug_callback_t android_aserver_callback = {
    .close = android_aserver_close,
    .start = android_aserver_start,
    .stop = android_aserver_stop,
    .pause = android_aserver_pause,
    .resume = android_aserver_start,
    .prepare = android_aserver_prepare,
    .transfer = android_aserver_transfer,
    .drain = android_aserver_drain,
    .pointer = android_aserver_pointer,
};

static int android_aserver_connect(void) {
    const char* path = getenv("ANDROID_ALSA_SERVER");
    if (!path || path[0] == '\0') return -EINVAL;
    size_t path_length = strlen(path);
    if (path_length >= sizeof(((struct sockaddr_un*)0)->sun_path)) return -ENAMETOOLONG;

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -errno;

    struct sockaddr_un address;
    memset(&address, 0, sizeof(address));
    address.sun_family = AF_UNIX;
    memcpy(address.sun_path, path, path_length + 1);

    int result;
    do {
        result = connect(fd, (struct sockaddr*)&address, sizeof(address));
    } while (result < 0 && errno == EINTR);
    if (result < 0) {
        int error = -errno;
        close(fd);
        return error;
    }
    return fd;
}

static int android_aserver_create(snd_pcm_t** pcmp, const char* name, snd_pcm_stream_t stream, int mode) {
    snd_pcm_android_aserver_t* android_aserver;
    
    if (stream != SND_PCM_STREAM_PLAYBACK) return -ENOTSUP;
    
    android_aserver = calloc(1, sizeof(snd_pcm_android_aserver_t));
    if (!android_aserver) return -ENOMEM;
    
    android_aserver->buffer_size = 0;
    android_aserver->io.version = SND_PCM_IOPLUG_VERSION;
    android_aserver->io.name = "ALSA <-> Android AServer PCM Plugin";
    android_aserver->io.callback = &android_aserver_callback;
    android_aserver->io.mmap_rw = 0;
    android_aserver->io.private_data = android_aserver;
    
    int res = -EINVAL;
    android_aserver->fd = android_aserver_connect();
    if (android_aserver->fd < 0) goto error;
    
    char* use_shm_value = getenv("ANDROID_ASERVER_USE_SHM");
    android_aserver->use_shm = use_shm_value && (strcmp(use_shm_value, "true") == 0 || strcmp(use_shm_value, "1") == 0);
    
    res = snd_pcm_ioplug_create(&android_aserver->io, name, stream, mode);
    if (res < 0) goto error;
    
    res = android_aserver_set_hw_constraint(&android_aserver->io);
    if (res < 0) {
        snd_pcm_ioplug_delete(&android_aserver->io);
        goto error;
    }
    
    *pcmp = android_aserver->io.pcm;
    return 0;
    
error:
    if (android_aserver->fd >= 0) close(android_aserver->fd);
    free(android_aserver);
    return res;    
}

SND_PCM_PLUGIN_DEFINE_FUNC(android_aserver) {
    snd_config_iterator_t i, next;
    
    snd_config_for_each(i, next, conf) {
        snd_config_t* n = snd_config_iterator_entry(i);
        const char* id;
        
        if (snd_config_get_id(n, &id) < 0) continue;
        if (strcmp(id, "type") == 0 || strcmp(id, "hint") == 0) continue;
        
        return -EINVAL;
    }
    
    int err = android_aserver_create(pcmp, name, stream, mode);
    return err;
}

SND_PCM_PLUGIN_SYMBOL(android_aserver);