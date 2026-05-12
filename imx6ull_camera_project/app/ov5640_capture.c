/*
 * ov5640_capture.c - OV5640 V4L2 图像采集程序
 * 适用于 i.MX6ULL + OV5640 (mx6s-csi)
 * 编译: arm-linux-gnueabihf-gcc -o ov5640_capture ov5640_capture.c -static
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <linux/videodev2.h>

#define DEVICE      "/dev/video1"   /* mx6s-csi 摄像头设备 */
#define DEFAULT_W   1024
#define DEFAULT_H   600
#define DEFAULT_N   10              /* 默认采集帧数 */
#define BUF_COUNT   4               /* 缓冲区数量 */

/* 全局变量 */
static int              fd = -1;
static void            *buffers[BUF_COUNT];
static unsigned int     buf_lengths[BUF_COUNT];
static int              width  = DEFAULT_W;
static int              height = DEFAULT_H;
static int              fps = 30;
static int              frame_count = DEFAULT_N;
static char             outfile[256] = "output.yuv";
static unsigned int     pixelformat = V4L2_PIX_FMT_YUYV;

/* ================================================================
 * 工具函数
 * ================================================================ */

static void print_usage(const char *name)
{
    printf("用法: %s [选项]\n", name);
    printf("选项:\n");
    printf("  -d DEV   设备节点 (默认: %s)\n", DEVICE);
    printf("  -w W     宽度 (默认: %d)\n", DEFAULT_W);
    printf("  -h H     高度 (默认: %d)\n", DEFAULT_H);
    printf("  -f FMT   像素格式: YUYV (默认) | NV12 | RGBP\n");
    printf("  -n N     采集帧数 (默认: %d, 0=无限)\n", DEFAULT_N);
    printf("  -o FILE  输出文件 (默认: %s)\n", outfile);
    printf("  -r FPS   帧率 (默认: %d)\n", fps);
}

static void xioctl(int fd, unsigned long request, void *arg)
{
    int r;
    do {
        r = ioctl(fd, request, arg);
    } while (r == -1 && errno == EINTR);
    if (r == -1) {
        perror("ioctl");
        exit(EXIT_FAILURE);
    }
}

/* ================================================================
 * V4L2 初始化
 * ================================================================ */

static void v4l2_open_device(void)
{
    struct stat st;

    if (stat(DEVICE, &st) == -1) {
        fprintf(stderr, "错误: 找不到设备 %s: %s\n", DEVICE, strerror(errno));
        exit(EXIT_FAILURE);
    }
    if (!S_ISCHR(st.st_mode)) {
        fprintf(stderr, "错误: %s 不是字符设备\n", DEVICE);
        exit(EXIT_FAILURE);
    }

    fd = open(DEVICE, O_RDWR | O_NONBLOCK, 0);
    if (fd == -1) {
        fprintf(stderr, "错误: 无法打开 %s: %s\n", DEVICE, strerror(errno));
        exit(EXIT_FAILURE);
    }
    printf("[OK] 打开设备: %s (fd=%d)\n", DEVICE, fd);
}

static void v4l2_query_cap(void)
{
    struct v4l2_capability cap;
    memset(&cap, 0, sizeof(cap));
    xioctl(fd, VIDIOC_QUERYCAP, &cap);

    printf("[OK] 驱动: %s\n", cap.driver);
    printf("     设备: %s\n", cap.card);
    printf("     总线: %s\n", cap.bus_info);
    printf("     版本: %u.%u.%u\n",
           (cap.version >> 16) & 0xFF,
           (cap.version >> 8) & 0xFF,
           cap.version & 0xFF);

    if (!(cap.capabilities & V4L2_CAP_VIDEO_CAPTURE)) {
        fprintf(stderr, "错误: 设备不支持视频捕获!\n");
        exit(EXIT_FAILURE);
    }
    if (!(cap.capabilities & V4L2_CAP_STREAMING)) {
        fprintf(stderr, "错误: 设备不支持流式 I/O!\n");
        exit(EXIT_FAILURE);
    }
    printf("[OK] 支持: VIDEO_CAPTURE + STREAMING\n");
}

static void v4l2_set_format(void)
{
    struct v4l2_format fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    fmt.fmt.pix.width       = width;
    fmt.fmt.pix.height      = height;
    fmt.fmt.pix.pixelformat = pixelformat;
    fmt.fmt.pix.field       = V4L2_FIELD_ANY;

    xioctl(fd, VIDIOC_S_FMT, &fmt);

    if (fmt.fmt.pix.pixelformat != pixelformat) {
        printf("[WARN] 驱动不支持 %c%c%c%c, 改用 %c%c%c%c\n",
               (pixelformat >> 0) & 0xFF, (pixelformat >> 8) & 0xFF,
               (pixelformat >> 16) & 0xFF, (pixelformat >> 24) & 0xFF,
               (fmt.fmt.pix.pixelformat >> 0) & 0xFF,
               (fmt.fmt.pix.pixelformat >> 8) & 0xFF,
               (fmt.fmt.pix.pixelformat >> 16) & 0xFF,
               (fmt.fmt.pix.pixelformat >> 24) & 0xFF);
        pixelformat = fmt.fmt.pix.pixelformat;
    }

    width  = fmt.fmt.pix.width;
    height = fmt.fmt.pix.height;

    printf("[OK] 格式: %dx%d, %c%c%c%c, stride=%d, size=%d\n",
           width, height,
           (pixelformat >> 0) & 0xFF, (pixelformat >> 8) & 0xFF,
           (pixelformat >> 16) & 0xFF, (pixelformat >> 24) & 0xFF,
           fmt.fmt.pix.bytesperline,
           fmt.fmt.pix.sizeimage);
}

static void v4l2_set_fps(void)
{
    struct v4l2_streamparm parm;
    memset(&parm, 0, sizeof(parm));
    parm.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    parm.parm.capture.timeperframe.numerator   = 1;
    parm.parm.capture.timeperframe.denominator = fps;

    if (ioctl(fd, VIDIOC_S_PARM, &parm) == 0) {
        printf("[OK] 帧率: %d/%d = %.2f fps\n",
               parm.parm.capture.timeperframe.denominator,
               parm.parm.capture.timeperframe.numerator,
               (float)parm.parm.capture.timeperframe.denominator /
               parm.parm.capture.timeperframe.numerator);
    } else {
        printf("[INFO] 设置帧率失败 (驱动可能不支持)\n");
    }
}

/* ================================================================
 * 缓冲区管理 (mmap 方式)
 * ================================================================ */

static void v4l2_request_buffers(void)
{
    struct v4l2_requestbuffers req;
    memset(&req, 0, sizeof(req));
    req.count  = BUF_COUNT;
    req.type   = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    req.memory = V4L2_MEMORY_MMAP;

    xioctl(fd, VIDIOC_REQBUFS, &req);

    if (req.count < 2) {
        fprintf(stderr, "错误: 缓冲区不足 (只有 %d 个)\n", req.count);
        exit(EXIT_FAILURE);
    }

    printf("[OK] 申请 %d 个缓冲区\n", req.count);
}

static void v4l2_mmap_buffers(void)
{
    struct v4l2_buffer buf;

    for (int i = 0; i < BUF_COUNT; i++) {
        memset(&buf, 0, sizeof(buf));
        buf.type   = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index  = i;
        xioctl(fd, VIDIOC_QUERYBUF, &buf);

        buf_lengths[i] = buf.length;
        buffers[i] = mmap(NULL, buf.length,
                          PROT_READ | PROT_WRITE,
                          MAP_SHARED, fd, buf.m.offset);

        if (buffers[i] == MAP_FAILED) {
            perror("mmap");
            exit(EXIT_FAILURE);
        }
        printf("[OK] 缓冲区[%d]: addr=%p, len=%d\n", i, buffers[i], buf.length);
    }
}

static void v4l2_queue_all_buffers(void)
{
    struct v4l2_buffer buf;
    for (int i = 0; i < BUF_COUNT; i++) {
        memset(&buf, 0, sizeof(buf));
        buf.type   = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index  = i;
        xioctl(fd, VIDIOC_QBUF, &buf);
    }
}

static void v4l2_stream_on(void)
{
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    xioctl(fd, VIDIOC_STREAMON, &type);
    printf("[OK] 开始采集...\n");
}

static void v4l2_stream_off(void)
{
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    xioctl(fd, VIDIOC_STREAMOFF, &type);
    printf("[OK] 停止采集\n");
}

/* ================================================================
 * 采集循环
 * ================================================================ */

static void capture_loop(void)
{
    int count = 0;
    struct v4l2_buffer buf;
    fd_set fds;
    struct timeval tv;
    FILE *fp = NULL;

    if (strlen(outfile) > 0) {
        fp = fopen(outfile, "wb");
        if (!fp) {
            perror("fopen");
            exit(EXIT_FAILURE);
        }
        printf("[OK] 输出文件: %s\n", outfile);
    }

    printf("\n>>> 开始采集 %d 帧 (Ctrl+C 中断) ...\n\n",
           frame_count == 0 ? 999999 : frame_count);

    while (frame_count == 0 || count < frame_count) {
        /* select() 等待数据 */
        FD_ZERO(&fds);
        FD_SET(fd, &fds);
        tv.tv_sec  = 2;
        tv.tv_usec = 0;

        int r = select(fd + 1, &fds, NULL, NULL, &tv);
        if (r == -1) {
            perror("select");
            break;
        } else if (r == 0) {
            fprintf(stderr, "[WARN] select timeout\n");
            continue;
        }

        /* 取出缓冲区 */
        memset(&buf, 0, sizeof(buf));
        buf.type   = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        xioctl(fd, VIDIOC_DQBUF, &buf);

        count++;
        printf("\r[%04d] 帧 seq=%d, bytesused=%d, timestamp=%ld.%06ld",
               count, buf.sequence, buf.bytesused,
               buf.timestamp.tv_sec, buf.timestamp.tv_usec);
        fflush(stdout);

        /* 保存到文件 */
        if (fp) {
            fwrite(buffers[buf.index], buf.bytesused, 1, fp);
        }

        /* 归还缓冲区 */
        xioctl(fd, VIDIOC_QBUF, &buf);
    }

    printf("\n\n[OK] 采集完成, 共 %d 帧\n", count);

    if (fp) fclose(fp);
}

/* ================================================================
 * 清理
 * ================================================================ */

static void v4l2_cleanup(void)
{
    for (int i = 0; i < BUF_COUNT; i++) {
        if (buffers[i] != MAP_FAILED && buffers[i] != NULL)
            munmap(buffers[i], buf_lengths[i]);
    }
    if (fd != -1) close(fd);
}

/* ================================================================
 * 命令行解析
 * ================================================================ */

static void parse_args(int argc, char *argv[])
{
    int opt;
    while ((opt = getopt(argc, argv, "d:w:h:f:n:o:r:")) != -1) {
        switch (opt) {
        case 'w':
            width = atoi(optarg);
            break;
        case 'h':
            height = atoi(optarg);
            break;
        case 'n':
            frame_count = atoi(optarg);
            break;
        case 'o':
            strncpy(outfile, optarg, sizeof(outfile) - 1);
            break;
        case 'r':
            fps = atoi(optarg);
            break;
        case 'f':
            if (strcmp(optarg, "YUYV") == 0)
                pixelformat = V4L2_PIX_FMT_YUYV;
            else if (strcmp(optarg, "NV12") == 0)
                pixelformat = V4L2_PIX_FMT_NV12;
            else if (strcmp(optarg, "RGBP") == 0)
                pixelformat = V4L2_PIX_FMT_RGB565;
            else {
                fprintf(stderr, "不支持的格式: %s\n", optarg);
                exit(EXIT_FAILURE);
            }
            break;
        default:
            print_usage(argv[0]);
            exit(EXIT_FAILURE);
        }
    }
}

/* ================================================================
 * main
 * ================================================================ */

int main(int argc, char *argv[])
{
    printf("========================================\n");
    printf("  OV5640 V4L2 图像采集程序\n");
    printf("  i.MX6ULL + OV5640 (mx6s-csi)\n");
    printf("========================================\n\n");

    parse_args(argc, argv);

    v4l2_open_device();
    v4l2_query_cap();
    v4l2_set_format();
    v4l2_set_fps();

    v4l2_request_buffers();
    v4l2_mmap_buffers();
    v4l2_queue_all_buffers();

    v4l2_stream_on();
    capture_loop();
    v4l2_stream_off();

    v4l2_cleanup();
    printf("\n[OK] 程序正常退出\n");
    return 0;
}
