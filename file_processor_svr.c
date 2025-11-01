/* * file_processor_svr.c (서버 프로그램) - [수정됨]
 * * 역할:
 * 1. 클라이언트(file_processor_clnt)가 연결할 때까지 대기합니다.
 * 2. FIFO(Named Pipe)를 통해 클라이언트로부터 '처리 모드'를 먼저 받습니다.
 * 3. 이후 클라이언트가 보내는 텍스트를 한 줄씩 받습니다.
 * 4. 받은 텍스트를 '처리 모드'에 맞게 가공합니다.
 * 5. 가공된 결과를 다시 FIFO를 통해 클라이언트에게 전송합니다.
 * 6. "END" 메시지를 받으면 통신을 종료하고 FIFO 파일을 삭제합니다.
 */

// --- 1. 필요한 헤더 파일 포함 ---
#include <stdio.h>      // 표준 입출력 (printf, ...)
#include <stdlib.h>     // 표준 라이브러리 (exit, ...)
#include <string.h>     // 문자열 처리 (strcmp, strlen, ...)
#include <fcntl.h>      // 파일 제어 (open, ...)
#include <sys/stat.h>   // 파일 상태 (mkfifo)
#include <sys/types.h>
#include <unistd.h>     // POSIX 시스템 콜 (read, write, close, unlink)
#include <ctype.h>      // 문자 처리 함수 (toupper, tolower, isspace)
#include <errno.h>      // 에러 번호 (errno, EEXIST)

// --- 2. 상수 정의 ---
#define C_S_FIFO "client_to_server_fifo"
#define S_C_FIFO "server_to_client_fifo"
#define BUFFER_SIZE 2048

// --- 3. 처리 모드별 헬퍼 함수 선언 ---
void process_count(char *line, int line_num, char *result);
void process_upper(char *line, int line_num, char *result);
void process_lower(char *line, int line_num, char *result);
void process_reverse(char *line, int line_num, char *result);

// --- 4. main 함수 시작 ---
int main() {
    // --- 5. 변수 선언 ---
    int fd_c_s;
    int fd_s_c;
    char buffer[BUFFER_SIZE];
    char result_buffer[BUFFER_SIZE];
    char mode[50];
    int line_count = 0;
    ssize_t bytes_read;

    // --- 6. FIFO 생성 ---
    if (mkfifo(C_S_FIFO, 0666) == -1 && errno != EEXIST) {
        perror("mkfifo (C_S_FIFO)");
        exit(EXIT_FAILURE);
    }
    if (mkfifo(S_C_FIFO, 0666) == -1 && errno != EEXIST) {
        perror("mkfifo (S_C_FIFO)");
        exit(EXIT_FAILURE);
    }

    printf("서버: 클라이언트를 기다리는 중...\n");

    // --- 7. FIFO 열기 ---
    fd_c_s = open(C_S_FIFO, O_RDONLY);
    if (fd_c_s == -1) {
        perror("open (C_S_FIFO)");
        exit(EXIT_FAILURE);
    }
    
    fd_s_c = open(S_C_FIFO, O_WRONLY);
    if (fd_s_c == -1) {
        perror("open (S_C_FIFO)");
        close(fd_c_s);
        exit(EXIT_FAILURE);
    }

    printf("서버: 클라이언트 연결됨.\n");

    // --- 8. '처리 모드' 먼저 수신 (★수정된 부분★) ---
    // (한번에 많이 읽으면 "mode"와 "line 1"이 겹쳐서 읽히는 문제를 해결하기 위해
    // 1바이트씩 읽어서 문자열의 끝(\0)을 정확히 찾습니다.)
    char m; // 1바이트씩 읽을 임시 변수
    int i = 0;
    // (sizeof(mode) - 1) 만큼만 읽어서 버퍼 오버플로우 방지
    while (read(fd_c_s, &m, 1) > 0 && i < (sizeof(mode) - 1)) {
        mode[i++] = m;
        if (m == '\0') { // 문자열의 끝(\0)을 만나면
            break; // 모드 읽기 중단
        }
    }
    mode[i] = '\0'; // 마지막에 NULL 문자 보장
    
    if (i == 0) { // 아무것도 못 읽었으면 오류
        perror("read (mode 수신 실패)");
        close(fd_c_s);
        close(fd_s_c);
        exit(EXIT_FAILURE);
    }
    printf("서버: 처리 모드 '%s' 수신.\n", mode);
    // (여기까지 수정됨)
    // --------------------------------------------------

    // --- 9. 메인 루프 (데이터 수신 -> 처리 -> 결과 전송) ---
    // (이제 이 루프는 "line 1"부터 정상적으로 읽기 시작합니다.)
    while ((bytes_read = read(fd_c_s, buffer, BUFFER_SIZE)) > 0) {
        
        if (strcmp(buffer, "END") == 0) {
            printf("서버: 'END' 메시지 수신. 종료합니다.\n");
            break;
        }

        line_count++;
        printf("  %d번째 줄 처리 중...\n", line_count);

        // --- 10. 모드에 따라 분기 처리 ---
        if (strcmp(mode, "count") == 0) {
            process_count(buffer, line_count, result_buffer);
        } else if (strcmp(mode, "upper") == 0) {
            process_upper(buffer, line_count, result_buffer);
        } else if (strcmp(mode, "lower") == 0) {
            process_lower(buffer, line_count, result_buffer);
        } else if (strcmp(mode, "reverse") == 0) {
            process_reverse(buffer, line_count, result_buffer);
        } else {
            sprintf(result_buffer, "Line %d: Invalid mode received", line_count);
        }

        // --- 11. 처리 결과 클라이언트에 전송 ---
        if (write(fd_s_c, result_buffer, strlen(result_buffer) + 1) == -1) {
            perror("write (결과 전송 실패)");
            break;
        }
    }

    if (bytes_read == -1) {
        perror("read");
    }

    // --- 12. 자원 정리 및 종료 ---
    close(fd_c_s);
    close(fd_s_c);
    unlink(C_S_FIFO);
    unlink(S_C_FIFO);

    printf("서버: 종료.\n");
    return 0;
}

// --- 13. 헬퍼 함수 정의 (이 부분은 수정 없음) ---

void process_count(char *line, int line_num, char *result) {
    int chars = 0;
    int words = 0;
    int in_word = 0;
    chars = strlen(line);
    for (int i = 0; line[i]; i++) {
        if (isspace(line[i])) { 
            in_word = 0;
        } else if (in_word == 0) {
            in_word = 1;
            words++;
        }
    }
    sprintf(result, "Line %d: %d chars, %d words", line_num, chars, words);
}

void process_upper(char *line, int line_num, char *result) {
    int i;
    for (i = 0; line[i]; i++) {
        result[i] = toupper(line[i]);
    }
    result[i] = '\0';
}

void process_lower(char *line, int line_num, char *result) {
    int i;
    for (i = 0; line[i]; i++) {
        result[i] = tolower(line[i]);
    }
    result[i] = '\0';
}

void process_reverse(char *line, int line_num, char *result) {
    int len = strlen(line);
    int i;
    for (i = 0; i < len; i++) {
        result[i] = line[len - 1 - i]; 
    }
    result[i] = '\0';
}