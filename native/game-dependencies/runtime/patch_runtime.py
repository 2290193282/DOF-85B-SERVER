"""Patch only the work copy of libstdc++'s file stream layout for vendor ABI."""
import argparse
import shutil
import re
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument('source', type=Path)
parser.add_argument('--build', type=Path)
parser.add_argument('--installed', type=Path)
args = parser.parse_args()
abi_changed = False

def patch_pair(path):
    text=path.read_text(encoding='utf-8')
    if '__dnf_pair_adl' in text:return
    marker='_GLIBCXX_BEGIN_NAMESPACE_VERSION'
    helper='''
#if __cplusplus >= 201103L
  // Evaluate ADL swap outside pair, where its member swap cannot hide it.
  // SFINAE keeps pair<const Key, Value> valid even when swap is unavailable.
  namespace __dnf_pair_adl {
    using std::swap;
    template<class T> auto check(int) -> integral_constant<bool,
      noexcept(swap(declval<T&>(), declval<T&>()))>;
    template<class> false_type check(...);
    template<class T> struct nothrow : decltype(check<T>(0)) { };
  }
#endif
'''
    text=text.replace(marker,marker+helper,1)
    text,count=re.subn(r'noexcept\(noexcept\(swap\(first, __p.first\)\)\s*&& noexcept\(swap\(second, __p.second\)\)\)',
                      'noexcept(__dnf_pair_adl::nothrow<_T1>::value && __dnf_pair_adl::nothrow<_T2>::value)',text)
    assert count==1
    with path.open('w',encoding='utf-8',newline='\n') as output:output.write(text)

patch_pair(args.source/'libstdc++-v3/include/bits/stl_pair.h')
if args.installed:
    for path in (args.installed/'include/c++').glob('*/bits/stl_pair.h'):patch_pair(path)
default_gthr = args.source / 'libgcc/gthr-default.h'
if not default_gthr.exists():
    shutil.copyfile(args.source / 'libgcc/gthr-posix.h', default_gthr)
mutex_header = args.source / 'libstdc++-v3/include/std/mutex'
text = mutex_header.read_text(encoding='utf-8')
if 'DNF Windows once retry' not in text:
    pattern = r'(    call_once\(once_flag& __once, _Callable&& __f, _Args&&\.\.\. __args\)\n    \{)(.*?)(\n    \})'
    match = re.search(pattern, text, re.S)
    assert match
    implementation = '''
#if defined(_WIN32)
      // DNF Windows once retry: unwind C++ exceptions in C++ rather than
      // through a winpthreads pthread_once callback. Keep once_flag at 4 bytes.
      for (;;) {
        if (__atomic_load_n(&__once._M_once, __ATOMIC_ACQUIRE) == 2) return;
        __gthread_once_t __expected = 0;
        if (__atomic_compare_exchange_n(&__once._M_once, &__expected, 1,
                                        false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
          try {
            auto __callable = std::__bind_simple(std::forward<_Callable>(__f),
                std::forward<_Args>(__args)...);
            __callable();
            __atomic_store_n(&__once._M_once, 2, __ATOMIC_RELEASE);
            return;
          } catch (...) {
            __atomic_store_n(&__once._M_once, 0, __ATOMIC_RELEASE);
            throw;
          }
        }
        __gthread_yield();
      }
#else
'''
    text = text[:match.start(2)] + implementation + match.group(2) + '\n#endif' + text[match.end(2):]
    with mutex_header.open('w', encoding='utf-8', newline='\n') as output:
        output.write(text)
    abi_changed = True
    if args.build:
        shutil.copyfile(mutex_header, args.build / 'include/mutex')
for os_header in (args.source / 'libstdc++-v3/config/os').glob('mingw32*/os_defines.h'):
    text = os_header.read_text(encoding='utf-8')
    if '#define _GLIBCXX_CDTOR_CALLABI __thiscall' in text:
        text = text.replace('#define _GLIBCXX_CDTOR_CALLABI __thiscall', '#define _GLIBCXX_CDTOR_CALLABI __attribute__((__cdecl__))')
        with os_header.open('w', encoding='utf-8', newline='\n') as output:
            output.write(text)
        abi_changed = True
header = args.source / 'libstdc++-v3/include/std/fstream'
text = header.read_text(encoding='utf-8')
if '__dnf_legacy_file_lock' not in text:
    needle = '      // MT lock inherited from libio or other low-level io library.'
    assert text.count(needle) == 1
    text = text.replace(needle, '''      // Preserve the Linux i386 vendor SDK layout on native Windows.
      struct __dnf_legacy_file_lock {
        __c_lock native;
        unsigned char reserved[24 - sizeof(__c_lock)];
        __dnf_legacy_file_lock() : native() { }
        __c_lock* operator&() { return &native; }
      };
      struct __dnf_legacy_file_state {
        __state_type native;
        unsigned char reserved[8 - sizeof(__state_type)];
        __dnf_legacy_file_state() : native() { }
        __dnf_legacy_file_state(const __state_type& value) : native(value) { }
        operator __state_type&() { return native; }
        operator const __state_type&() const { return native; }
      };
''' + needle)
    import re
    text, count = re.subn(r'__c_lock\s+_M_lock;', '__dnf_legacy_file_lock _M_lock;', text)
    assert count == 1
    for member in ('_M_state_beg', '_M_state_cur', '_M_state_last'):
        text, count = re.subn(r'__state_type\s+' + member + ';', '__dnf_legacy_file_state ' + member + ';', text)
        assert count == 1
    with header.open('w', encoding='utf-8', newline='\n') as output:
        output.write(text)
print(header)
unique = args.source / 'libstdc++-v3/include/bits/unique_ptr.h'
text = unique.read_text(encoding='utf-8')
if '__remove_cv' in text:
    with unique.open('w', encoding='utf-8', newline='\n') as output:
        output.write(text.replace('__remove_cv', '__dnf_remove_cv'))
deallocation = args.source / 'libstdc++-v3/libsupc++/del_op.cc'
text = deallocation.read_text(encoding='utf-8')
if 'DNF sized delete compatibility' not in text:
    with deallocation.open('a', encoding='utf-8', newline='\n') as output:
        output.write('''
// DNF sized delete compatibility for a modern GCC compiling the old runtime.
void operator delete(void* pointer, std::size_t) _GLIBCXX_USE_NOEXCEPT
{ ::operator delete(pointer); }
void operator delete[](void* pointer, std::size_t) _GLIBCXX_USE_NOEXCEPT
{ ::operator delete[](pointer); }
''')
if args.build:
    changed = abi_changed
    generated_os = args.build / 'include/i686-w64-mingw32/bits/os_defines.h'
    text = generated_os.read_text(encoding='utf-8')
    if '#define _GLIBCXX_CDTOR_CALLABI __thiscall' in text:
        text = text.replace('#define _GLIBCXX_CDTOR_CALLABI __thiscall', '#define _GLIBCXX_CDTOR_CALLABI __attribute__((__cdecl__))')
        with generated_os.open('w', encoding='utf-8', newline='\n') as output:
            output.write(text)
        changed = True
    headers = [args.build / 'config.h', args.build / 'include/i686-w64-mingw32/bits/c++config.h']
    for path in headers:
        text = path.read_text(encoding='utf-8')
        if '/* #undef _GLIBCXX_HAS_GTHREADS */' in text:
            text = text.replace('/* #undef _GLIBCXX_HAS_GTHREADS */', '#define _GLIBCXX_HAS_GTHREADS 1')
            with path.open('w', encoding='utf-8', newline='\n') as output:
                output.write(text)
            changed = True
    if changed:
        # These Makefiles disable dependency tracking. Recompile every runtime
        # source after correcting the standalone configure gthr-default path.
        for directory in ('libsupc++', 'src/c++98', 'src/c++11', 'src'):
            for path in (args.source / 'libstdc++-v3' / directory).glob('*.cc'):
                path.touch()
