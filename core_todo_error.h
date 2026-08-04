#pragma once

/*
* 自定义错误类
* 继承于std::exception
*/

#include "stdafx.h"

#include <stdexcept>

namespace todo::core
{
	class Error :public std::exception
	{
	public:
		Error(const std::string& mes) :mes_(mes) {}

		const char* what() const noexcept { return mes_.c_str(); }
		std::string getMessage() const { return mes_; }

	private:
		std::string mes_;
	};
}