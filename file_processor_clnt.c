/* * file_processor_clnt.c (클라이언트 프로그램)
 * * 역할:
 * 1. 사용자로부터 <input_file>과 <mode>를 입력받음
 * 2. <input_file>을 한 줄씩 읽음
 * 3. FIFO(Named Pipe)를 통해 서버 프로세스(file_processor_svr)에게 한 줄씩 전송
 * 4. 서버로부터 처리된 결과를 다시 FIFO로 받아서 화면에 출력
 * 5. 모든 처리가 끝나면 "END" 메시지를 보내고 통계 정보를 출력
 */

#include <stdio.h>      // 표준 입출력 함수 (printf, fopen, fgets, ...)
#include <stdlib.h>     // 표준 라이브러리 (exit, malloc, ...)
#include <string.h>     // 문자열 처리 함수 (strcmp, strlen, ...)
#include <fcntl.h>      // 파일 제어 함수 (open, O_RDONLY, O_WRONLY)
#include <sys/stat.h>   // 파일 상태 함수 (mkfifo)
#include <sys/types.h>  // 기본 시스템 데이터 타입
#include <unistd.h>     // POSIX 시스템 콜 (write, read, close, ...)
#include <time.h>       // 시간 측정 함수 (clock)
#include <errno.h>      // 에러 번호 (errno, EEXIST)

// 서버와 통신하기 위한 두 개의 FIFO(파이프) 경로를 정의
#define C_S_FIFO "client_to_server_fifo" // 클라이언트 -> 서버
#define S_C_FIFO "server_to_client_fifo" // 서버 -> 클라이언트

// 한 번에 읽고 쓸 최대 버퍼 크기를 정의
#define BUFFER_SIZE 2048

int main(int argc, char *argv[]) {

    int fd_c_s; // 클라이언트 -> 서버 FIFO의 파일 디스크립터(ID)
    int fd_s_c; // 서버 -> 클라이언트 FIFO의 파일 디스크립터(ID)
    FILE *fp;   // 입력 파일을 가리킬 파일 포인터
    
    char buffer[BUFFER_SIZE];       // 파일에서 한 줄 읽어올 버퍼
    char result_buffer[BUFFER_SIZE]; // 서버로부터 결과 받을 버퍼
    
    int line_count = 0; // 총 처리한 줄 수
    
    clock_t start, end; // 프로그램 실행 시간 측정을 위한 변수
    double cpu_time_used; // 측정된 시간을 초 단위로 저장할 변수

    // 프로그램 실행 시 필요한 인수가 3개(실행파일, 입력파일, 모드)가 맞는지 확인
    if (argc != 3) {
        // 사용법이 틀리면 표준 에러(stderr)로 사용법을 출력하고 종료
        fprintf(stderr, "사용법: %s <input_file> <mode>\n", argv[0]);
        fprintf(stderr, "모드: count, upper, lower, reverse\n");
        exit(EXIT_FAILURE); // 비정상 종료
    }

    // 인수를 변수에 저장하여 가독성을 높임
    char *input_file = argv[1];
    char *mode = argv[2];

    // 사용자가 입력한 모드가 4가지(count, upper, lower, reverse) 중 하나인지 확인
    if (strcmp(mode, "count") != 0 && strcmp(mode, "upper") != 0 &&
        strcmp(mode, "lower") != 0 && strcmp(mode, "reverse") != 0) {
        fprintf(stderr, "오류: 유효하지 않은 모드입니다. (count, upper, lower, reverse 중 하나)\n");
        exit(EXIT_FAILURE);
    }

    start = clock(); // 처리 시간 측정 시작

    // mkfifo: FIFO(Named Pipe) 파일을 생성
    // 0666: 파일 권한 (읽기/쓰기 허용)
    // (errno != EEXIST): 만약 에러가 발생했는데, 그 이유가 '이미 존재해서'(EEXIST)가 아니라면
    //                    심각한 오류이므로 프로그램을 종료함. (이미 있으면 그냥 넘어감)
    if (mkfifo(C_S_FIFO, 0666) == -1 && errno != EEXIST) {
        perror("mkfifo (C_S_FIFO)"); // mkfifo 에러 메시지 출력
        exit(EXIT_FAILURE);
    }
    if (mkfifo(S_C_FIFO, 0666) == -1 && errno != EEXIST) {
        perror("mkfifo (S_C_FIFO)");
        exit(EXIT_FAILURE);
    }

    // FIFO 열기 (서버-클라이언트 연결)
    // (중요) open 함수는 '블로킹(blocking)' 모드로 동작
    printf("클라이언트: 서버 연결 시도 중...\n");
    
    // C_S_FIFO를 쓰기 전용(O_WRONLY)으로 엽니다.
    // (서버가 이 파일을 O_RDONLY로 열 때까지 여기서 '대기'합니다.)
    fd_c_s = open(C_S_FIFO, O_WRONLY); 
    if (fd_c_s == -1) {
        perror("open (C_S_FIFO)");
        exit(EXIT_FAILURE);
    }
    
    // S_C_FIFO를 읽기 전용(O_RDONLY)으로 엽니다.
    // (서버가 이 파일을 O_WRONLY로 열 때까지 여기서 '대기'합니다.)
    fd_s_c = open(S_C_FIFO, O_RDONLY); 
    if (fd_s_c == -1) {
        perror("open (S_C_FIFO)");
        close(fd_c_s); // 앞에서 연 fd_c_s를 닫아줍니다.
        exit(EXIT_FAILURE);
    }
    
    // 두 개의 open이 모두 성공하면, 서버와 클라이언트가 성공적으로 연결된 것
    printf("클라이언트: 서버 연결됨.\n");

    // 입력 파일 열기 
    fp = fopen(input_file, "r"); // "r" = 읽기 모드
    if (fp == NULL) {
        perror("fopen (입력 파일 열기 실패)");
        close(fd_c_s);
        close(fd_s_c);
        exit(EXIT_FAILURE);
    }

    // 서버에 '처리 모드' 전송 
    // (중요) 파일 내용을 보내기 전에, 서버가 어떤 작업을 해야 할지 '모드'부터 알려줌.
    // strlen(mode) + 1: 문자열의 끝을 알리는 NULL(\0) 문자까지 함께 보냅니다.
    if (write(fd_c_s, mode, strlen(mode) + 1) == -1) {
        perror("write (mode 전송 실패)");
        fclose(fp);
        close(fd_c_s);
        close(fd_s_c);
        exit(EXIT_FAILURE);
    }

    // 메인 루프 (파일 읽기 -> 전송 -> 결과 수신)
    // fgets: 파일(fp)에서 한 줄을 읽어 buffer에 저장합니다. 파일 끝(EOF)에 도달하면 NULL을 반환합니다.
    while (fgets(buffer, BUFFER_SIZE, fp) != NULL) {
        line_count++; // 처리한 줄 수 증가

        // fgets는 줄바꿈 문자(\n)까지 함께 읽어옵니다.
        // strcspn: buffer에서 "\n" 문자가 처음 나오는 위치(인덱스)를 찾습니다.
        // buffer[...]=0: 해당 위치에 0 (NULL 문자)를 넣어서 줄바꿈 문자를 제거합니다.
        buffer[strcspn(buffer, "\n")] = 0; 

        printf("  %d번째 줄 전송...\n", line_count);
        
        // 서버에 한 줄 데이터 전송 (NULL 문자 포함)
        if (write(fd_c_s, buffer, strlen(buffer) + 1) == -1) {
            perror("write (line data 전송 실패)");
            break; // 오류 발생 시 루프 중단
        }

        // (중요) 서버로부터 결과를 받을 때까지 '대기'합니다.
        // read: fd_s_c(서버->클라이언트 파이프)로부터 데이터를 읽어 result_buffer에 저장합니다.
        // bytes_read: 실제로 읽어온 바이트 수가 저장됩니다.
        ssize_t bytes_read = read(fd_s_c, result_buffer, BUFFER_SIZE);
        
        if (bytes_read > 0) { // 데이터를 성공적으로 읽었으면
            result_buffer[bytes_read] = '\0'; // 안전을 위해 문자열 끝에 NULL 문자 추가
            printf("  %d번째 줄 결과 수신: %s\n", line_count, result_buffer);
        } else if (bytes_read == 0) { // 서버가 파이프를 닫았으면
            printf("  서버가 연결을 닫았습니다.\n");
            break;
        } else { // 읽기 오류 발생
            perror("read (결과 수신 실패)");
            break;
        }
    }

    // 파일 처리가 모두 끝났음을 서버에게 알리기 위해 "END" 메시지를 보냄
    printf("클라이언트: 모든 파일 전송 완료. END 메시지 전송.\n");
    // "END" (3바이트) + NULL (1바이트) = 총 4바이트 전송
    if (write(fd_c_s, "END", 4) == -1) { 
        perror("write (END 전송 실패)");
    }

    // 통계 정보 출력
    end = clock(); // 처리 시간 측정 종료
    // CLOCKS_PER_SEC: 1초당 clock 틱 수. (double)로 형변환하여 소수점 계산
    cpu_time_used = ((double)(end - start)) / CLOCKS_PER_SEC; 

    printf("\n  === 처리 통계 ===\n");
    printf("  처리 모드: %s\n", mode);
    printf("  처리한 줄 수: %d줄\n", line_count);
    printf("  소요 시간: %.2f초\n", cpu_time_used); // 소수점 2자리까지 출력

    // 자원 정리 및 종료
    fclose(fp);       // 파일 포인터 닫기
    close(fd_c_s);    // 클라이언트 -> 서버 FIFO 닫기
    close(fd_s_c);    // 서버 -> 클라이언트 FIFO 닫기

    printf("클라이언트: 종료.\n");
    return 0; // 정상 종료
}