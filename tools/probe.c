#include <stdio.h>
#include <string.h>
#include "own_protocol.h"
#include "scs_translator.h"
int main(void){
  char line[512];
  while(fgets(line,sizeof line,stdin)){
    line[strcspn(line,"\r\n")]=0; if(!*line) continue;
    own_frame_t f; own_to_scs_result_t r; memset(&r,0,sizeof r);
    if(!own_parse_frame(line,&f)){ printf("PARSE_FAIL %s\n",line); continue; }
    if(!own_to_scs(&f,&r)){ printf("REJECT %s\n",line); continue; }
    printf("OK %s ->",line);
    if(r.handled_locally) printf(" LOCAL[%.40s]",r.local_reply);
    for(size_t i=0;i<r.frame_count;i++){ printf(" "); for(size_t j=0;j<r.frames[i].len;j++) printf("%02X",r.frames[i].bytes[j]); }
    printf("\n");
  }
  return 0;
}
