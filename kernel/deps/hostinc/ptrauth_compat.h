/*
 * Compatibility for Linux LLVM headers older than Apple's clang 21.
 * The builtin exists and the target has arm64e pointer authentication;
 * only the public function-pointer discriminator macro is missing.
 */
#ifndef HAKIOS_PTRAUTH_COMPAT_H
#define HAKIOS_PTRAUTH_COMPAT_H
#include <ptrauth.h>
#ifndef ptrauth_function_pointer_type_discriminator
#if defined(__has_builtin) && __has_builtin(__builtin_ptrauth_type_discriminator)
#define ptrauth_function_pointer_type_discriminator(__type) \
	__builtin_ptrauth_type_discriminator(__type)
#else
#define ptrauth_function_pointer_type_discriminator(__type) ((ptrauth_extra_data_t)0)
#endif
#endif
#endif
