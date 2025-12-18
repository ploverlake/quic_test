#ifndef ASIO_STUB_HPP
#define ASIO_STUB_HPP

#include <cstdlib>
#include <exception>
#include <iostream>
#include "asio/detail/config.hpp"

#if defined(ASIO_NO_EXCEPTIONS)
namespace asio {
namespace detail {

template <typename Exception>
void throw_exception(const Exception& e ASIO_SOURCE_LOCATION_PARAM) {
  std::cerr << "ASIO Exception: " << e.what() << std::endl;
  std::abort();
}

}  // namespace detail
}  // namespace asio
#endif  // defined(ASIO_NO_EXCEPTIONS)

#endif  // ASIO_STUB_HPP
