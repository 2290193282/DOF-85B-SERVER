#pragma once
extern "C" void dnf_tss_prepare_stack() noexcept;
namespace dnf { namespace tss { class ElfImage;void* ProtectAntibotStack(ElfImage&,void*); } }
