#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <unistd.h>

/**  your part 2 user code here  **/

#define VIDEO_BYTES 16 // number of characters to read from /dev/video
int screen_x, screen_y;
int main(int argc, char *argv[])
{
    int video_FD;                      // file descriptor
    char c, video_buffer[VIDEO_BYTES]; // buffer for video char data
    char command[64];                  // buffer for command data

    // Open the character device driver
    if ((video_FD = open("/dev/video", O_RDWR)) == -1)
    {
        printf("Error opening /dev/video: %s\n", strerror(errno));
        return -1;
    }

    // Read VGA screen size from the video driver
    ssize_t r = read(video_FD, video_buffer, sizeof(video_buffer) - 1);
    if (r > 0)
    {
        video_buffer[r] = '\0';
        if (sscanf(video_buffer, "%d %d", &screen_x, &screen_y) != 2)
        {
            fprintf(stderr, "Warning: failed to parse resolution, got: '%s' -- using defaults %d x %d\n",
                    video_buffer, screen_x, screen_y);
        }
        else
        {
            printf("Screen size: %d x %d\n", screen_x, screen_y);
        }
    }
    else
    {
        fprintf(stderr, "Warning: read from /dev/video returned %zd, using default resolution %d x %d\n",
                r, screen_x, screen_y);
    }

    // Draw a few lines

    // diagonal from bottom-left to top-right (yellow)
    snprintf(command, sizeof(command), "line %d,%d %d,%d 0x%04X\n",
             0, screen_y - 1, screen_x - 1, 0, 0xFFE0); // yellow
    write(video_FD, command, strlen(command));

    // diagonal from bottom-left to center (cyan)
    snprintf(command, sizeof(command), "line %d,%d %d,%d 0x%04X\n",
             0, screen_y - 1, (screen_x >> 1) - 1, 0, 0x07FF); // cyan
    write(video_FD, command, strlen(command));

    // diagonal from bottom-left to quarter-width (green)
    snprintf(command, sizeof(command), "line %d,%d %d,%d 0x%04X\n",
             0, screen_y - 1, (screen_x >> 2) - 1, 0, 0x07E0); // green
    write(video_FD, command, strlen(command));

    // center cross (white horizontal and vertical)
    snprintf(command, sizeof(command), "line %d,%d %d,%d 0x%04X\n",
             0, screen_y / 2, screen_x - 1, screen_y / 2, 0xFFFF); // white horizontal
    write(video_FD, command, strlen(command));
    snprintf(command, sizeof(command), "line %d,%d %d,%d 0x%04X\n",
             screen_x / 2, 0, screen_x / 2, screen_y - 1, 0xFFFF); // white vertical
    write(video_FD, command, strlen(command));

    // border rectangle (red)
    snprintf(command, sizeof(command), "line %d,%d %d,%d 0x%04X\n",
             0, 0, screen_x - 1, 0, 0xF800); // top
    write(video_FD, command, strlen(command));
    snprintf(command, sizeof(command), "line %d,%d %d,%d 0x%04X\n",
             0, screen_y - 1, screen_x - 1, screen_y - 1, 0xF800); // bottom
    write(video_FD, command, strlen(command));
    snprintf(command, sizeof(command), "line %d,%d %d,%d 0x%04X\n",
             0, 0, 0, screen_y - 1, 0xF800); // left
    write(video_FD, command, strlen(command));
    snprintf(command, sizeof(command), "line %d,%d %d,%d 0x%04X\n",
             screen_x - 1, 0, screen_x - 1, screen_y - 1, 0xF800); // right
    write(video_FD, command, strlen(command));

    close(video_FD);

    return 0;
}
