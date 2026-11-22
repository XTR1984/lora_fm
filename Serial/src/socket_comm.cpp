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


int socket_readByteWithTimeout(int s, uint8_t* byte, unsigned long timeoutMs) {
    fd_set readfds;
    struct timeval tv;
    FD_ZERO(&readfds);
    FD_SET(s, &readfds);
    tv.tv_sec  = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;

    int r = select(s + 1, &readfds, NULL, NULL, &tv);
    if (r == 0) return 0;
    if (r < 0)  return (errno == EINTR) ? 0 : -1;

    int received = recv(s, byte, 1, 0);
    if (received <= 0) return -1;   // 0 — разрыв, <0 — ошибка
    return 1;
}

int socket_readDataSize(int s, uint16_t* dataSize, unsigned long timeoutMs) {
    uint8_t lowByte, highByte;
    int r = socket_readByteWithTimeout(s, &lowByte, timeoutMs);
    if (r != 1) return r;
    r = socket_readByteWithTimeout(s, &highByte, timeoutMs);
    if (r != 1) return r;
    *dataSize = (uint16_t)lowByte | ((uint16_t)highByte << 8);
    return 1;
}

int socket_fill_txbuffer(int s, uint8_t* buffer, int size, unsigned long timeoutMs) {
    int n = 0;
    unsigned long lastProgress = millis();

    while (n < size) {
        fd_set readfds;
        struct timeval tv = {0, 100000};   // опрос 100 мс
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

        int readed = recv(s, buffer + n, size - n, 0);
        if (readed == 0) return -1;        // соединение закрыто
        if (readed < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        n += readed;
        lastProgress = millis();           // прогресс — сбрасываем таймаут
    }
    return 1;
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
      Serial.println("get init");
      // init:freq:rate:bitrate
      //SX127x_begin();
      if(radio_get_version() != 0x12) {
          snprintf(response, resp_size, "fail read version");
      } else {
          char *token = strtok((char*)cmd, ":");
          token = strtok(NULL, ":"); // freq
          if(token) {
              int freq1 = atoi(token);
              radio_set_freq(freq1);
          }
          
          token = strtok(NULL, ":"); // rate
          int rate;
          if(token) rate = atoi(token);
          
          token = strtok(NULL, ":"); // bitrate
          if(token) {
              int bitrate = atoi(token);
              radio_set_bitrate(bitrate);
          }
          
          digitalWrite(LED, HIGH);
          bindex = 0;
          snprintf(response, resp_size, "ok");
      }
  }
  else if(strncmp(cmd, "setfreq", 7) == 0) {
      char *token = strtok((char*)cmd, ":");
      token = strtok(NULL, ":");
      if(token) {
          SX127x_standby();
          int freq1 = atoi(token);
          radio_set_freq(freq1);
          snprintf(response, resp_size, "ok");
      }
  }
  else if(strncmp(cmd, "read", 4) == 0) {
      //SX127x_standby();
      radio_rxmode();
      mode = MODE_RX;
      timerstart();
      snprintf(response, resp_size, "RX started");
  }
  else if(strncmp(cmd, "write", 5) == 0) {
      Serial.println("get write");    
      char *token = strtok((char*)cmd, ":");
      token = strtok(NULL, ":");
      if(token) {
          SX127x_standby();
          int pwr = atoi(token);
          radio_set_power(pwr);
          bool begin = true;

          do {
            if(!begin) radio_wait_ready();
            snprintf(response, resp_size, "ready");
            send(s, response, strlen(response), 0);
            
            uint16_t dataSize;
            bool res = socket_readDataSize(s, &dataSize, 1000);
            Serial.printf("data size = %u\r\n", dataSize);    
            if(dataSize == 0 || dataSize > BUFFERSIZE || !res) {
                snprintf(response, resp_size, "Data error");
                totalstop();
                blink(2);
                break;    
            } else {
                txsize = dataSize;
                
                bool good = socket_fill_txbuffer(s, prevbuffer, dataSize, 2000);
                if(!good) {
                    snprintf(response, resp_size, "Buffer error");
                    totalstop();
                    blink(3);
                    break;
                } else {
                    Serial.println("buffer filled");
                    if (begin){    
                        cur_txsize = dataSize;
                        prevbuffer = buffer2;
                        radio_txmode();
                        mode = MODE_TX;
                        timerstart();
                        snprintf(response, resp_size, "TX started");
                        begin = false;
                    }    

                }
            }  
        }while(true);
      }
  }
  else if(strncmp(cmd, "carrier", 7) == 0) {
      char *token = strtok((char*)cmd, ":");
      token = strtok(NULL, ":");
      if(token) {
          SX127x_standby();
          //radio
          //SX127x_set_frequency(&freq);
          int pwr = atoi(token);
          radio_set_power(pwr);
          radio_txmode();
          snprintf(response, resp_size, "Carrier ON for 5s");
          send(s, response, strlen(response), 0);
          delay(5000);
          radio_reset();
          snprintf(response, resp_size, "Carrier OFF");
      }
  }
  else if(strncmp(cmd, "stop", 4) == 0) {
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
  int cmd_status;

  while(1) {
    //Serial.print("get tcp command\n");

      cmd_status = get_tcp_command(s, cmd_buffer, sizeof(cmd_buffer), 1000);
      if(cmd_status == -1) {
          
        Serial.print("Connection closed or error\n");
        sighandler();
        pthread_exit(NULL);
      }
      
      if(cmd_status == 1) {
          Serial.print("process tcp command\n");
          process_tcp_command(s, cmd_buffer, response, sizeof(response));
          
          char full_response[512];
          snprintf(full_response, sizeof(full_response), "%s\r\n> ", response);
          send(s, full_response, strlen(full_response), 0);
      }
      
      if(do_quit) {
          printf("Exiting command worker\n");
          pthread_exit(NULL);
      }
  }
  return NULL;
}


static void *tcp_worker(void *arg)
{
	struct llist *curelem,*prev;
	int bytesleft,bytessent, index;
	struct timeval tv= {1,0};
	struct timespec ts;
	struct timeval tp;
	fd_set writefds;
	int r = 0;


	while(1) {
		if(do_quit)
			pthread_exit(0);

			//bytesleft = curelem->len;
      bytesleft = 100;
			index = 0;
			bytessent = 0;
			while(bytesleft > 0) {
				FD_ZERO(&writefds);
				FD_SET(s, &writefds);
				tv.tv_sec = 1;
				tv.tv_usec = 0;
				r = select(s+1, NULL, &writefds, NULL, &tv);
				if(r) {
					//bytessent = send(s,  &curelem->data[index], bytesleft, 0);
					bytesleft -= bytessent;
					index += bytessent;
				}
				if(bytessent == SOCKET_ERROR || do_quit) {
						printf("worker socket bye\n");
						sighandler();
						pthread_exit(NULL);
				}
			}
	}
}






void start_tcp(){

  pthread_mutex_init(&exit_cond_lock, NULL);
  pthread_cond_init(&cond, NULL);
  pthread_cond_init(&exit_cond, NULL);

  ///
  int client_socket;
  int ip_protocol;
  int socket_id;
  int bind_err;
  int listen_error;
	int netPort = 1234;
	fd_set readfds;
	struct timeval tv= {1,0};
	//struct timespec ts;
	//struct timeval tp;
	socklen_t rlen;
	struct sockaddr_storage local, remote;
	pthread_attr_t attr;


  char addr_str[128];

  struct sockaddr_in destAddr;
  destAddr.sin_addr.s_addr = htonl(INADDR_ANY); //Change hostname to network byte order
  destAddr.sin_family = AF_INET;		//Define address family as Ipv4
  destAddr.sin_port = htons(netPort); 	//Define PORT
  int addr_family = AF_INET;				//Define address family as Ipv4
  ip_protocol = IPPROTO_TCP;			//Define protocol as TCP
  inet_ntoa_r(destAddr.sin_addr, addr_str, sizeof(addr_str) - 1);

  /* Create TCP socket*/
  int  listensocket = socket(addr_family, SOCK_STREAM, ip_protocol);
  if (listensocket < 0)
  {
    Serial.printf( "Unable to create socket: errno %d\r\n", errno);
  }
  Serial.println( "Socket created");

  int r = 1;
  setsockopt(listensocket, SOL_SOCKET, SO_REUSEADDR, (char *)&r, sizeof(int));
  //setsockopt(listensocket, SOL_SOCKET, SO_LINGER, (char *)&ling, sizeof(ling));

  /* Bind a socket to a specific IP + port */
  bind_err = bind(listensocket, (struct sockaddr *)&destAddr, sizeof(destAddr));
  if (bind_err != 0)
  {
    Serial.printf( "Socket unable to bind: errno %d\r\n", errno);
  }
  Serial.println( "Socket binded");

  ///	

  r = fcntl(listensocket, F_GETFL, 0);
  r = fcntl(listensocket, F_SETFL, r | O_NONBLOCK);

  while(1) {
    Serial.print("listening...\n");
    listen(listensocket,1);

    while(1) {
        FD_ZERO(&readfds);
        FD_SET(listensocket, &readfds);
        tv.tv_sec = 1;
        tv.tv_usec = 0;
        r = select(listensocket+1, &readfds, NULL, NULL, &tv);
        if(do_quit) {
          goto out;
        } else if(r) {
          rlen = sizeof(remote);
          s = accept(listensocket,(struct sockaddr *)&remote, &rlen);
          break;
        }
    }

  //		setsockopt(s, SOL_SOCKET, SO_LINGER, (char *)&ling, sizeof(ling));

  /*		getnameinfo((struct sockaddr *)&remote, rlen,
        remhostinfo, NI_MAXHOST,
        remportinfo, NI_MAXSERV, NI_NUMERICSERV);*/
    Serial.println("client accepted!"); // %s %s\n", remhostinfo, remportinfo);

    
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 8192);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_JOINABLE);
    //r = pthread_create(&tcp_worker_thread, &attr, tcp_worker, NULL);
    //if (r != 0) {
       //Serial.printf("pthread_create command failed: %d\n", r);
    //}
    r = pthread_create(&command_thread, &attr, command_worker, NULL);
    if (r != 0) {
      Serial.printf("pthread_create command failed: %d\n", r);
    }
    pthread_attr_destroy(&attr);

    void *status;
    pthread_join(tcp_worker_thread, &status);
    pthread_join(command_thread, &status);

    closesocket(s);

    Serial.println( "all threads dead..");

    do_quit = 0;
  }

  out:
    closesocket(listensocket);
    closesocket(s);

  Serial.println( "bye!");
  while (1) { 
    vTaskDelay(1000 / portTICK_PERIOD_MS); 
  }
}



// static void *command_worker(void *arg)
// {
// 	int left, received = 0;
// 	fd_set readfds;
// 	struct command cmd={0, 0};
// 	struct timeval tv= {1, 0};
// 	int r = 0;
// 	uint32_t tmp;

// 	while(1) {
// 		left=sizeof(cmd);
// 		while(left >0) {
// 			FD_ZERO(&readfds);
// 			FD_SET(s, &readfds);
// 			tv.tv_sec = 1;
// 			tv.tv_usec = 0;
// 			r = select(s+1, &readfds, NULL, NULL, &tv);
// 			if(r) {
// 				received = recv(s, (char*)&cmd+(sizeof(cmd)-left), left, 0);
// 				left -= received;
// 			}
// 			if(received == SOCKET_ERROR || do_quit) {
// 				printf("comm recv bye\n");
// 				sighandler();
// 				pthread_exit(NULL);
// 			}
// 		}
// 		switch(cmd.cmd) {
// 		case 0x01:
// 			printf("set freq %d\n", ntohl(cmd.param));
// 			rtlsdr_set_center_freq(dev,ntohl(cmd.param));
// 			break;
// 		case 0x02:
// 			printf("set sample rate %d\n", ntohl(cmd.param));
// 			rtlsdr_set_sample_rate(dev, ntohl(cmd.param));
// 			break;
// 		case 0x03:
// 			printf("set gain mode %d\n", ntohl(cmd.param));
// 			rtlsdr_set_tuner_gain_mode(dev, ntohl(cmd.param));
// 			break;
// 		case 0x04:
// 			printf("set gain %d\n", ntohl(cmd.param));
// 			rtlsdr_set_tuner_gain(dev, ntohl(cmd.param));
// 			break;
// 		case 0x05:
// 			printf("set freq correction %d\n", ntohl(cmd.param));
// 			rtlsdr_set_freq_correction(dev, ntohl(cmd.param));
// 			break;
// 		case 0x06:
// 			tmp = ntohl(cmd.param);
// 			printf("set if stage %d gain %d\n", tmp >> 16, (short)(tmp & 0xffff));
// 			rtlsdr_set_tuner_if_gain(dev, tmp >> 16, (short)(tmp & 0xffff));
// 			break;
// 		case 0x07:
// 			printf("set test mode %d\n", ntohl(cmd.param));
// 			rtlsdr_set_testmode(dev, ntohl(cmd.param));
// 			break;
// 		case 0x08:
// 			printf("set agc mode %d\n", ntohl(cmd.param));
// 			rtlsdr_set_agc_mode(dev, ntohl(cmd.param));
// 			break;
// 		case 0x09:
// 			printf("set direct sampling %d\n", ntohl(cmd.param));
// 			rtlsdr_set_direct_sampling(dev, ntohl(cmd.param));
// 			break;
// 		case 0x0a:
// 			printf("set offset tuning %d\n", ntohl(cmd.param));
// 			rtlsdr_set_offset_tuning(dev, ntohl(cmd.param));
// 			break;
// 		case 0x0b:
// 			printf("set rtl xtal %d\n", ntohl(cmd.param));
// 			rtlsdr_set_xtal_freq(dev, ntohl(cmd.param), 0);
// 			break;
// 		case 0x0c:
// 			printf("set tuner xtal %d\n", ntohl(cmd.param));
// 			rtlsdr_set_xtal_freq(dev, 0, ntohl(cmd.param));
// 			break;
// 		case 0x0d:
// 			printf("set tuner gain by index %d\n", ntohl(cmd.param));
// 			set_gain_by_index(dev, ntohl(cmd.param));
// 			break;
// 		case 0x0e:
// 			printf("set bias tee %d\n", ntohl(cmd.param));
// 			rtlsdr_set_bias_tee(dev, (int)ntohl(cmd.param));
// 			break;
// 		default:
// 			break;
// 		}
// 		cmd.cmd = 0xff;
// 	}
// }


// static void sendDataTask(void *pvParameters)
// {
//     char addr_str[128];		// char array to store client IP
//     int bytes_received;		// immediate bytes received
//     int addr_family;		// Ipv4 address protocol variable

//     while (1)
//     {
//         struct sockaddr_in destAddr;
//         destAddr.sin_addr.s_addr = htonl(INADDR_ANY); //Change hostname to network byte order
//         destAddr.sin_family = AF_INET;		//Define address family as Ipv4
//         destAddr.sin_port = htons(tcpPort); 	//Define PORT
//         addr_family = AF_INET;				//Define address family as Ipv4
//         ip_protocol = IPPROTO_TCP;			//Define protocol as TCP
//         inet_ntoa_r(destAddr.sin_addr, addr_str, sizeof(addr_str) - 1);

//         /* Create TCP socket*/
//         socket_id = socket(addr_family, SOCK_STREAM, ip_protocol);
//         if (socket_id < 0)
//         {
//             log_e( "Unable to create socket: errno %d", errno);
//             break;
//         }
//         Serial.println( "Socket created");

//         /* Bind a socket to a specific IP + port */
//         bind_err = bind(socket_id, (struct sockaddr *)&destAddr, sizeof(destAddr));
//         if (bind_err != 0)
//         {
//             log_e( "Socket unable to bind: errno %d", errno);
//             break;
//         }
//         Serial.println( "Socket binded");

//         /* Begin listening for clients on socket */
//         listen_error = listen(socket_id, 3);
//         if (listen_error != 0)
//         {
//             log_e( "Error occured during listen: errno %d", errno);
//             break;
//         }
//         Serial.println( "Socket listening");

//         	struct sockaddr_in sourceAddr; // Large enough for IPv4
//         	socklen_t addrLen = sizeof(sourceAddr);
//         	/* Accept connection to incoming client */
//         	client_socket = accept(socket_id, (struct sockaddr *)&sourceAddr, &addrLen);
//           int nodelay = 1;

//           int send_buf_size = 64 * 1024;  
//           setsockopt(client_socket, SOL_SOCKET, SO_SNDBUF, &send_buf_size, sizeof(send_buf_size));
//           setsockopt(client_socket, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(int));
//         	if (client_socket < 0)
//         	{
//         		log_e( "Unable to accept connection: errno %d", errno);
//         		break;
//         	}
//         	Serial.println( "Socket accepted");

//         while (1) {
//             digitalWrite(LED,!digitalRead(LED));
//             log_d( "Start send %d", bufi);
//             int sent = send(client_socket,buffers[bufi] ,BUFFERL, 0);
//             //int sent = send(client_socket,"hello" ,5, 0);
//             if (sent < 0) {
//                log_e( "Send failed");
//                break;
//             }
                  
                
//             log_d( "End send %d", bufi);
//             bufi++;
//             if (bufi>=BUFFERN) bufi =0;

// //            }    
//             //delay(1);
//         }

//         close(client_socket);
//         close(socket_id);
//         Serial.println( "Client disconnected");

//     }
//     vTaskDelete(NULL);

// }
