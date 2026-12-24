# 번들 시드 비교하기

x86-64 리눅스에서 C11을 지원하는 GCC 또는 Clang, libc 헤더, POSIX 셸과 gzip을 준비하세요. 두 소스 트리를 검토하고 버전이 맞는 Jihoop을 jihoop-boot 옆에 둡니다. 낯선 코드는 격리된 호스트에서 확인하세요. jihoop-boot 안에서 실행합니다.

```sh
./verify ../jihoop
```

일치한 파일마다 출력되는 해시와 종료 코드 0을 확인하세요. 결과는 검토한 소스와 변환기, 호스트 도구에 의존합니다. 소스 자체의 안전성은 보장하지 않습니다.

[문제 해결](troubleshooting.md)
