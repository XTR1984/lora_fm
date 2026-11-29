#include "socket_comm.h"
#include <Arduino.h>
#include <lwipopts.h>
//#include "sdkconfig.h"
#include <lwip/err.h>
#include <lwip/sockets.h>
#include <lwip/sys.h>
#include <lwip/netdb.h>

#include "common.h"
#include <pthread.h>
#include "radio.h"


// https://docs.espressif.com/projects/esp-idf/en/v5.2.2/esp32s2/api-guides/wifi.html#how-to-improve-wi-fi-performance


// Возврат: >0 — прочитано, 0 — таймаут, -1 — ошибка/разрыв
static int recv_fill(int s, uint8_t *buf, int size, unsigned long timeoutMs)
{
    int n = 0;
    unsigned long lastProgress = millis();

    while (n < size) {
        fd_set readfds;
        struct timeval tv = {0, 100000};      // 100 мс
        FD_ZERO(&readfds);
        FD_SET(s, &readfds);

        int r = select(s + 1, &readfds, NULL, NULL, &tv);
        if (r < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (r == 0) {
            if (millis() - lastProgress >= timeoutMs) return 0;
            continue;
        }

        int got = recv(s, buf + n, size - n, 0);
        if (got == 0) return -1;
        if (got < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        n += got;
        lastProgress = millis();
    }
    return n;
}

// Возврат: >0 — отправлено, 0 — таймаут, -1 — ошибка/разрыв
static int send_all(int s, const uint8_t *buf, int size, unsigned long timeoutMs)
{
    int n = 0;
    unsigned long lastProgress = millis();

    while (n < size) {
        fd_set writefds;
        struct timeval tv = {0, 100000};
        FD_ZERO(&writefds);
        FD_SET(s, &writefds);

        int r = select(s + 1, NULL, &writefds, NULL, &tv);
        if (r < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (r == 0) {
            if (millis() - lastProgress >= timeoutMs) return 0;
            continue;
        }

        int sent = send(s, buf + n, size - n, 0);
        if (sent <= 0) {
            if (errno == EINTR) continue;
            Serial.println("sent <0 ");
            return -1;
        }
        n += sent;
        lastProgress = millis();
    }
    return n;
}


static int create_listen_socket(int port)
{
    struct sockaddr_in addr;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(port);

    int ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls < 0) { Serial.printf("socket err %d\n", errno); return -1; }

    int r = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &r, sizeof(r));

    if (bind(ls, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        Serial.printf("bind %d err %d\n", port, errno);
        closesocket(ls);
        return -1;
    }
    if (listen(ls, 1) != 0) {
        Serial.printf("listen %d err %d\n", port, errno);
        closesocket(ls);
        return -1;
    }

    // non-blocking, чтобы select работал и можно было проверить do_quit
    int fl = fcntl(ls, F_GETFL, 0);
    fcntl(ls, F_SETFL, fl | O_NONBLOCK);
    return ls;
}

static int accept_with_select(int ls)
{
    fd_set readfds;
    struct timeval tv;

    while (!do_quit) {
        FD_ZERO(&readfds);
        FD_SET(ls, &readfds);
        tv.tv_sec  = 1;
        tv.tv_usec = 0;
        int r = select(ls + 1, &readfds, NULL, NULL, &tv);
        if (r > 0) {
            struct sockaddr_storage remote;
            socklen_t rlen = sizeof(remote);
            int s = accept(ls, (struct sockaddr *)&remote, &rlen);
            if (s >= 0) {
                int flag = 1;
                setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (char *)&flag, sizeof(flag));
                return s;
            }
        }
    }
    return -1;
}


// Возврат: 1 — команда получена, 0 — пока нет, -1 — ошибка/разрыв
int get_tcp_command(int s, char *buffer, int buffer_size, unsigned long timeoutMs) {
    static int idx = 0;
    static bool sawCR = false;
    fd_set readfds;
    struct timeval tv;
    char ch;

    if (buffer_size <= 1) return -1;

    FD_ZERO(&readfds);
    FD_SET(s, &readfds);
    tv.tv_sec  = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;

    int r = select(s + 1, &readfds, NULL, NULL, &tv);
    if (r == 0) return 0;
    if (r < 0)  return -1;

    int received = recv(s, &ch, 1, 0);
    if (received <= 0) return -1;

    Serial.print(ch);
    if (sawCR) {
        if (ch != '\n') return -1;
        sawCR = false;
        if (idx == 0) return 0;          // 
        buffer[idx] = '\0';
        idx = 0;
        return 1;
    }

    if (ch == '\r') { sawCR = true;  return 0; }
    if (ch == '\n') return -1;           // 

    if (idx >= buffer_size - 1) return -1;
    buffer[idx++] = ch;
    return 0;
}


void process_tcp_command(int s, const char *cmd, char *response, int resp_size) {
  response[0] = '\0';
  printf("cmd is %s", cmd);

  if(strncmp(cmd, "init", 4) == 0) {
      Serial.println("got init!");
      radio_init();
      if(radio_get_version() != 0x12) {
          snprintf(response, resp_size, "fail read version");
      } else {
          char *token = strtok((char*)cmd, ":");
          token = strtok(NULL, ":");            // freq
          if(token) radio_set_freq(atoi(token));
          token = strtok(NULL, ":");            // rate
          if(token) {  rate = atoi(token);  }
          token = strtok(NULL, ":");            // bitrate
          if(token) radio_set_bitrate(atoi(token));

          digitalWrite(LED, HIGH);
          bindex = 0;
          snprintf(response, resp_size, "ok");
      }
  }
  else if(strncmp(cmd, "setfreq", 7) == 0) {
      Serial.println("got setfreq!");
      char *token = strtok((char*)cmd, ":");
      token = strtok(NULL, ":");
      if(token) { 
        SX127x_standby(); 
        radio_set_freq(atoi(token)); 
        snprintf(response, resp_size, "ok"); 
     }
  }
  else if(strncmp(cmd, "read", 4) == 0) {
      Serial.println("got read!");
      radio_rxmode();
      rx_active = true;      
      snprintf(response, resp_size, "RX started");
  }
  else if(strncmp(cmd, "write", 5) == 0) {
      Serial.println("got write!");
      char *token = strtok((char*)cmd, ":");
      token = strtok(NULL, ":");
      if(token) {
          SX127x_standby();
          radio_set_power(atoi(token));

          //  состояния TX, tcp_worker сам начнёт заполнять буферы
          txsize    = 0;
          cur_size = 0;
          prevbuffer = buffer1;   
          airbuffer = buffer2;   
          tx_active = true;

          snprintf(response, resp_size, "TX started");
      }
  }
  else if(strncmp(cmd, "carrier", 7) == 0) {
      char *token = strtok((char*)cmd, ":");
      token = strtok(NULL, ":");
      if(token) {
          SX127x_standby();
          radio_set_power(atoi(token));
          radio_txmode();
          snprintf(response, resp_size, "Carrier ON for 5s");
          send(s, response, strlen(response), 0);
          delay(5000);
          radio_reset();
          snprintf(response, resp_size, "Carrier OFF");
      }
  }
  else if(strncmp(cmd, "stop", 4) == 0) {
      tx_active = false;
      rx_active = false;
      totalstop();
      led_state = false;
      digitalWrite(LED, led_state);
      snprintf(response, resp_size, "Stopped");
  }
  else {
      snprintf(response, resp_size, "Unknown command");
  }
}
 


static void *command_worker(void *arg)
{
    char cmd_buffer[256];
    char response[256];

    while (1) {
        int st = get_tcp_command(cmd_sock, cmd_buffer, sizeof(cmd_buffer), 1000);
        if (st == -1) {
            Serial.print("Command socket closed\n");
            sighandler();
            pthread_exit(NULL);
        }

        if (st == 1) {
            process_tcp_command(cmd_sock, cmd_buffer, response, sizeof(response));

            char full_response[512];
            snprintf(full_response, sizeof(full_response), "%s\r\n", response);
            send(cmd_sock, full_response, strlen(full_response), 0);
        }

        if (do_quit) {
            printf("Exiting command worker\n");
            pthread_exit(NULL);
        }
    }
    return NULL;
}



static void *tcp_worker(void *arg)
{
    int s = data_sock;    
    bool begin = true;
    while (!do_quit) {
        
        if (tx_active) {
            if (begin) {
                begin = false;
                int got = recv_fill(s, prevbuffer, BUFFERSIZE, 1000);
                if (got <= 0) {
                    tx_active = false;
                    totalstop();
                    blink(3);
                    continue;
                }
                txsize = got;
                radio_swap_buffers(txsize);
                radio_txmode();
                continue;
            }

            
            int got = recv_fill(s, prevbuffer, BUFFERSIZE, 1000);
            if (got > 0) {
               txsize = got;
            }
            else{
                txsize = 0;
            }

            radio_wait_ready();
            if (txsize>0) {
                mode=MODE_TX;
                radio_swap_buffers(txsize);
            }
            else {
                totalstop();
                char response[100];
                snprintf(response, sizeof(response), "writed\r\n");
                send(cmd_sock, response, strlen(response), 0);
                tx_active = false;
            }

            
            continue;
        }
        
        if (rx_active) {
            if (radio_wait_ready()) {
                led_state = !led_state;
                digitalWrite(LED, led_state);
                radio_swap_buffers(BUFFERSIZE);
                mode=MODE_RX;

                int sent = send_all(s, prevbuffer, BUFFERSIZE, 500);
                if (sent <= 0) {
                    // разрыв/ошибка — выходим из RX
                    rx_active = false;
                    totalstop();
                    continue;
                }
            }
            continue;
        }

        /* ---------- Idle ---------- */
        vTaskDelay(10 / portTICK_PERIOD_MS);
    }

    pthread_exit(NULL);
}





void start_tcp(void)
{
    pthread_mutex_init(&exit_cond_lock, NULL);
    pthread_cond_init(&cond, NULL);
    pthread_cond_init(&exit_cond, NULL);

    const int CMD_PORT  = 1234;
    const int DATA_PORT = 1235;

    int cmd_listen  = create_listen_socket(CMD_PORT);
    int data_listen = create_listen_socket(DATA_PORT);
    if (cmd_listen < 0 || data_listen < 0) {
        Serial.println("listen socket create failed");
        return;
    }

    while (1) {
        Serial.print("listening cmd/data...\n");

        // --- ждём оба клиента ---
        cmd_sock  = accept_with_select(cmd_listen);
        if (cmd_sock < 0)  goto out;
        Serial.println("cmd client accepted");

        data_sock = accept_with_select(data_listen);
        if (data_sock < 0) { closesocket(cmd_sock); goto out; }
        Serial.println("data client accepted");

        tx_active = false;
        rx_active = false;
        do_quit   = 0;

        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 16384);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_JOINABLE);

        if (pthread_create(&command_thread, &attr, command_worker, NULL) != 0)
            Serial.println("pthread_create command failed");
        if (pthread_create(&tcp_worker_thread, &attr, tcp_worker, NULL) != 0)
            Serial.println("pthread_create data failed");

        pthread_attr_destroy(&attr);

        void *status;
        pthread_join(command_thread, &status);
        pthread_join(tcp_worker_thread, &status);

        closesocket(cmd_sock);
        closesocket(data_sock);
        cmd_sock = data_sock = -1;

        Serial.println("all threads dead..");
        do_quit = 0;
    }

out:
    closesocket(cmd_listen);
    closesocket(data_listen);
    Serial.println("bye!");
    while (1) vTaskDelay(1000 / portTICK_PERIOD_MS);
}

