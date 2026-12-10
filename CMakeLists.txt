cmake_minimum_required(VERSION 3.31)

if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
	set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0")
endif()

project(libmdparser VERSION 0.5.0)

add_library(libmdparser STATIC
    include/mdparser/mdparser.h
    include/mdparser/stringview.h
    source/parser.cpp
)
target_include_directories(libmdparser PUBLIC "include")
target_compile_features(libmdparser PUBLIC cxx_std_23)
set_target_properties(libmdparser PROPERTIES OUTPUT_NAME mdparser)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
	target_compile_options(libmdparser PRIVATE
		-Wall
		-Wextra
		-Wpedantic
		-Wconversion
		-Wshadow
	)
endif()

option(LIBMDPARSER_SANITIZE "Instrument the library and tests with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
set(libmdparser_sanitize_flags)
if(LIBMDPARSER_SANITIZE)
	if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
		message(FATAL_ERROR "LIBMDPARSER_SANITIZE requires Clang or GCC")
	endif()
	set(libmdparser_sanitize_flags -fsanitize=address,undefined -fno-omit-frame-pointer)
	target_compile_options(libmdparser PRIVATE ${libmdparser_sanitize_flags})
endif()

option(LIBMDPARSER_UNITTESTING "Enable unit testing" ON)
if(LIBMDPARSER_UNITTESTING)

	enable_testing()

	set(BUILD_GMOCK 0)
	set(INSTALL_GTEST 0)
	add_subdirectory(tests/googletest)

    add_executable(mdparser_unittests
        "tests/mdparsertest.cpp"
    )

    target_link_libraries(mdparser_unittests
        PRIVATE
            gtest_main
            libmdparser
    )

	if(LIBMDPARSER_SANITIZE)
		target_compile_options(mdparser_unittests PRIVATE ${libmdparser_sanitize_flags})
		target_link_options(mdparser_unittests PRIVATE ${libmdparser_sanitize_flags})
	endif()

	option(LIBMDPARSER_COVERAGE "Instrument libmdparser and the unit tests for code coverage" OFF)
	if(LIBMDPARSER_COVERAGE)
		if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
			message(FATAL_ERROR "LIBMDPARSER_COVERAGE requires Clang")
		endif()
		set(libmdparser_coverage_flags -fprofile-instr-generate -fcoverage-mapping)
		target_compile_options(libmdparser PRIVATE ${libmdparser_coverage_flags})
		target_compile_options(mdparser_unittests PRIVATE ${libmdparser_coverage_flags})
		target_link_options(mdparser_unittests PRIVATE -fprofile-instr-generate)

		set(mdparser_coverage_dir "${CMAKE_BINARY_DIR}/coverage/$<CONFIG>")
		set(mdparser_coverage_profdata "${mdparser_coverage_dir}/mdparser.profdata")
		set(mdparser_coverage_args
			$<TARGET_FILE:mdparser_unittests>
			-instr-profile=${mdparser_coverage_profdata}
			"${CMAKE_SOURCE_DIR}/source/"
		)
		add_custom_target(mdparser_coverage
			COMMAND ${CMAKE_COMMAND} -E rm -rf "${mdparser_coverage_dir}"
			COMMAND ${CMAKE_COMMAND} -E env
				"LLVM_PROFILE_FILE=${mdparser_coverage_dir}/mdparser.profraw"
				$<TARGET_FILE:mdparser_unittests>
			COMMAND xcrun llvm-profdata merge -sparse "${mdparser_coverage_dir}/mdparser.profraw"
				-o "${mdparser_coverage_profdata}"
			COMMAND xcrun llvm-cov show ${mdparser_coverage_args}
				-format=html "-output-dir=${mdparser_coverage_dir}/html"
			COMMAND xcrun llvm-cov report ${mdparser_coverage_args}
			DEPENDS mdparser_unittests
			COMMENT "Running unit tests and generating the coverage report"
			VERBATIM
		)
	endif()

	if(CMAKE_XCODE_BUILD_SYSTEM EQUAL 12)
		add_custom_command(
			TARGET mdparser_unittests
			POST_BUILD
			COMMAND
				codesign --force -s - $<TARGET_FILE:mdparser_unittests>
		)
	endif()

	include(GoogleTest)
	gtest_discover_tests(mdparser_unittests)

endif()
