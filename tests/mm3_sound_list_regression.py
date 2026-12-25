"""The game's list of playing sounds never keeps a sound that is gone (src/mm3_sound_list.c, issue 66).

Runs the real generated list code (add, hand over an ended sound, empty, walk) with our destructor, node removal and
walk, and with the game's own. The sounds, their update and the heap are stand-ins; freed memory is overwritten, as
the crash report showed it."""
from pathlib import Path
import re
import subprocess
import tempfile

import cc

ROOT = Path(__file__).resolve().parents[1]
GEN = ROOT / "src/recomp/gen"
OURS = ("000CC242", "000CE547", "000CE60F")
STUBS = {"0016FF04", "00170EEE", "00170ED1", "000CC34E", "000CC242"}
ROOTS = ("000CE5CC", "000CE5B3", "000CE569", "000CE547", "000CE60F")

PROGRAM = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RECOMP_GENERATED_CODE
#include "mm3_recomp_types.h"
#ifdef _MSC_VER
#pragma warning(disable:4102)
#endif
ptrdiff_t g_xbox_mem_offset;
uint32_t g_xbox_code_lo=0x12000,g_xbox_code_hi=0x260000;
RECOMP_TLS uint32_t g_eax,g_ecx,g_edx,g_esp,g_ebx,g_esi,g_edi,g_ebp,g_seh_ebp,g_fs_base,g_eflags;
RECOMP_TLS int g_fp_top,g_df,g_fp_cmp;
RECOMP_TLS uint16_t g_fp_control_word,g_fp_cc;
RECOMP_TLS double g_fp_stack[8];
volatile uint32_t g_icall_trace[ICALL_TRACE_SIZE],g_icall_trace_idx;
volatile uint64_t g_icall_count;
recomp_func_t recomp_lookup(uint32_t va);
recomp_func_t recomp_lookup_kernel(uint32_t va){(void)va;return 0;}
recomp_func_t recomp_lookup_manual(uint32_t va){(void)va;return 0;}
void recomp_icall_fail_log(uint32_t va){printf("no function at %%08X\n",va);exit(99);}
void recomp_icall_not_code_log(uint32_t va){printf("no code at %%08X\n",va);exit(99);}
void recomp_unimpl(const char*text,uint32_t va){(void)text;(void)va;exit(98);}
%(prototypes)s
%(bodies)s
recomp_func_t recomp_lookup(uint32_t va){switch(va){%(table)s}return 0;}
#define LIST 0x3C6074u
#define ENDED 0x3C6080u
#define VTABLE 0x3727C8u
static uint32_t top=0x500000u,live;
static int walk_of,action,updates[8];
static uint32_t sound[8];
static void check(int ok,const char*what){if(!ok){printf("FAIL %%s\n",what);exit(3);}}
void sub_0016FF04(void){uint32_t n=MEM32(g_esp+4);g_eax=top;MEM32(top-4)=n;top+=(n+31u)&~15u;live++;g_esp+=8;}   /* stdcall */
void sub_00170EEE(void){sub_0016FF04();g_esp-=4;}   /* the same, cdecl */
void mm3_sound_list_freed(uint32_t);
void sub_00170ED1(void){uint32_t p=MEM32(g_esp+4);
 if(p){if(FIXED)mm3_sound_list_freed(p);check(MEM32(p-4)!=0,"freed twice");memset((void*)XBOX_PTR(p),0x54,MEM32(p-4));MEM32(p-4)=0;live--;}g_esp+=4;}
static void call1(void(*f)(void),uint32_t a){uint32_t e=g_esp;PUSH32(g_esp,a);PUSH32(g_esp,0x12345u);f();check(g_esp==e,"stack");}
static void release(uint32_t p){uint32_t e=g_esp;PUSH32(g_esp,p);PUSH32(g_esp,0x12346u);sub_00170ED1();g_esp+=4;check(g_esp==e,"stack");}
/* what 0x000CC242 does with the list, and its last write */
void sub_000CC242_original(void){uint32_t s=g_ecx;g_edi=MEM32(s+0x80);PUSH32(g_esp,0xCC259u);sub_000CE547();MEM32(s)=0x372770u;g_esp+=4;}
static void destroy(int i){uint32_t s=sound[i],b=g_ebx,si=g_esi,di=g_edi;g_ecx=s;PUSH32(g_esp,0x7A62Au);
 if(FIXED)sub_000CC242();else sub_000CC242_original();
 g_ebx=b;g_esi=si;g_edi=di;release(s);sound[i]=0;}
static void play(int i){uint32_t s=sound[i];if(!MEM32(s+0x80)){call1(sub_000CE5CC,s);MEM32(s+0x80)=g_eax;}}
static void create(int i){uint32_t e=g_esp;PUSH32(g_esp,0xA8);PUSH32(g_esp,0x12347u);sub_0016FF04();check(g_esp==e,"stack");
 sound[i]=g_eax;memset((void*)XBOX_PTR(g_eax),0,0xA8);MEM32(g_eax)=VTABLE;MEM32(g_eax+0x84)=i;}
/* a sound's update: the ended ones hand their handle over, as 0x000CC34E */
static void end(uint32_t s){g_edi=s+0x80;PUSH32(g_esp,MEM32(g_edi));PUSH32(g_esp,0xCC377u);sub_000CE5B3();MEM32(s+0x80)=0;}
void sub_000CC34E(void){uint32_t s=g_esi,b=g_ebx,di=g_edi;int i;
 if(MEM32(s)!=VTABLE){printf("update of a sound that is gone\n");exit(2);}
 check(MEMF(g_esp+4)==0.25f,"seconds");i=(int)MEM32(s+0x84);updates[i]++;
 if(i==walk_of)switch(action){
  case 1:destroy(i);break;                             /* itself */
  case 2:destroy(i-1);break;                           /* the next one on the list */
  case 3:end(s);destroy(i);break;
  case 4:end(s);break;
  case 5:destroy(i);destroy(i-1);break;}
 g_ebx=b;g_edi=di;g_esi=s;g_esp+=8;}
static void frame(void){float t=0.25f;uint32_t a;memcpy(&a,&t,4);memset(updates,0,sizeof updates);
 g_ebx=0x11111111;g_esi=0x22222222;g_edi=0x33333333;
 call1(sub_000CE60F,a);check(g_ebx==0x11111111&&g_esi==0x22222222&&g_edi==0x33333333,"registers");
 PUSH32(g_esp,0x12348u);sub_000CE569();}
static int listed(void){uint32_t h=MEM32(LIST+4),n,c=0;for(n=MEM32(h);n!=h;n=MEM32(n)){c++;check(MEM32(MEM32(n)+4)==n,"links");}
 check(c==MEM32(LIST+8),"count");return(int)c;}
int main(int argc,char**argv){int i;(void)argc;
 g_xbox_mem_offset=(ptrdiff_t)calloc(0x800000,1);g_esp=0x400000;
 MEM32(LIST+4)=0x3F0000;MEM32(0x3F0000)=MEM32(0x3F0004)=0x3F0000;
 for(i=0;i<4;i++){create(i);play(i);play(i);}
 check(listed()==4,"four playing");walk_of=-1;frame();for(i=0;i<4;i++)check(updates[i]==1,"each once");
 walk_of=2;action=atoi(argv[1]);
 if(action==6){MEM32(sound[2]+0x80)=0;destroy(2);}     /* lost its handle */
 if(action==7){release(sound[2]);sound[2]=0;}          /* freed without its destructor */
 frame();check(updates[3]==1&&updates[0]==1,"the others still run");
 frame();check(updates[2]==(action==0||action==2),"gone or ended");
 {int left=action==0?4:action==5?2:3;check(listed()==left,"left on the list");
  if(action==4){play(2);check(listed()==4,"played again");frame();check(updates[2]==1,"runs again");}}
 for(i=0;i<4;i++)if(sound[i])destroy(i);
 frame();check(listed()==0,"empty");
 printf("ok live=%%u\n",live);return 0;}
'''


def generated():
    found = {}
    for path in sorted(GEN.glob("recomp_0*.c")):
        for match in re.finditer(r"^void sub_([0-9A-F]{8})\(void\)\n\{.*?^\}", path.read_text(encoding="utf-8"), re.S | re.M):
            found[match.group(1)] = match.group(0)
    # The vector fill is written by hand.
    manual = (ROOT / "src/recomp_manual.c").read_text(encoding="utf-8")
    found["0007A4BD"] = re.search(r"^void sub_0007A4BD\(void\)\n\{.*?^\}", manual, re.S | re.M).group(0)
    return found


def closure(found):
    todo, bodies = list(ROOTS), {}
    while todo:
        name = todo.pop()
        if name in bodies or name in STUBS:
            continue
        bodies[name] = found[name]
        todo += re.findall(r"\bsub_([0-9A-F]{8})\b", found[name])
        # Some calls name only the address.
        todo += [n for n in re.findall(r"CALL\w*\(\s*0x([0-9A-F]{8})u", found[name]) if n in found]
    return bodies


def main():
    bodies = closure(generated())
    names = set(bodies) | STUBS
    prototypes = "\n".join(f"void sub_{n}(void);" for n in sorted(names))
    table = "".join(f"case 0x{n}u:return sub_{n};" for n in sorted(bodies))
    scratch = ROOT / "conformance_tmp"
    scratch.mkdir(exist_ok=True)
    results = {}
    with tempfile.TemporaryDirectory(prefix="sound-list-", dir=scratch) as directory:
        folder = Path(directory)
        (folder / "recomp_types.h").write_text('#include "mm3_recomp_types.h"\n')
        for fixed in (0, 1):
            text = "\n".join(re.sub(rf"^void sub_{n}\(", f"void sub_{n}_original(", b) if fixed and n in OURS else b
                             for n, b in bodies.items())
            extra = "\n".join(f"void sub_{n}_original(void);" for n in OURS)
            program = folder / f"list{fixed}.c"
            program.write_text(f"#define FIXED {fixed}\n" + PROGRAM % {"prototypes": prototypes + "\n" + extra, "bodies": text, "table": table}
                               + (f'\n#undef LIST\n#undef ENDED\n#include "{(ROOT / "src/mm3_sound_list.c").as_posix()}"\n' if fixed
                                  else "\nvoid mm3_sound_list_freed(uint32_t block){(void)block;}\nvoid sub_000CC242(void){}\n"))
            executable = folder / (f"list{fixed}" + cc.exe_suffix())
            subprocess.run(cc.compile_command([program], executable, includes=[folder, ROOT / "src", ROOT / "tools/xboxrecomp/include"],
                                              std="c11", optimize="none", dynamic_crt=True, obj=folder / f"list{fixed}.obj"), check=True)
            for action in range(8):
                results[fixed, action] = subprocess.run([str(executable), str(action)], capture_output=True, text=True, timeout=60)

    # Without the fix: normal play is fine; a sound that goes the wrong way is walked again.
    for action in (0, 4):
        assert results[0, action].returncode == 0, (action, results[0, action])
    for action in (1, 6, 7):
        assert results[0, action].returncode != 0, (action, results[0, action])
    for action in range(8):
        done = results[1, action]
        print(action, results[0, action].returncode, done.returncode, done.stdout.strip(), done.stderr.strip()[:110])
        assert done.returncode == 0, (action, done)
        assert ("[MM3_SOUND_LIST]" in done.stderr) == (action in (6, 7)), done
    print("PASS sound list: nothing that is gone stays on it, whichever way it went; normal play is unchanged")


if __name__ == "__main__":
    main()
