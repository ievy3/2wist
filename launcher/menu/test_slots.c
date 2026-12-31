// cc test_slots.c -o /tmp/test_slots && /tmp/test_slots
#include "slots.h"
#include <assert.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
static void fixture(const char *name, time_t date,int data) {
    FILE *f=fopen(name,"w");
    assert(f);
    if(data) fputs("fixture",f);
    assert(!fclose(f));
    struct timespec times[2]={{date,0},{date,0}};
    assert(!utimensat(AT_FDCWD,name,times,0));
}
int main(void) {
    char root[]="/tmp/2wist-slots-XXXXXX";
    const char *game="별밤.v1";                      // a dot in the name is not an ending
    assert(mkdtemp(root) && !chdir(root) && !mkdir("save",0700));
    assert(!slot_info_read(root,game).latest);
    fixture("save/별밤.v1.state",10,1);
    fixture("save/별밤.v1.3.state",30,1);
    fixture("save/별밤.v1.10.state",20,1);
    fixture("save/별밤.v1.5.state.tmp",90,1);
    fixture("save/별밤.v1.7.state",88,0);
    struct slot_info s=slot_info_read(root,game);
    assert(s.latest==3 && s.modified==30 && s.filled==517);
    assert(!slot_info_read(root,"other").filled);
    assert(!unlink("save/별밤.v1.3.state"));
    assert(slot_info_read(root,game).latest==10);
    assert(!unlink("save/별밤.v1.10.state"));
    assert(slot_info_read(root,game).latest==1);
    assert(!unlink("save/별밤.v1.state") && !unlink("save/별밤.v1.5.state.tmp") && !unlink("save/별밤.v1.7.state"));
    assert(!rmdir("save") && !chdir("/") && !rmdir(root));
    puts("Slot metadata tests passed");
}
