# Project Vibrant Motion

#### 介绍
我们的比赛参赛项目仓库。

目前单片机部分ESP32、STM32的代码已存放到这里。

#### 使用说明

目前文档存放在 /doc/复赛文档下。

* 参赛队员需要**仔细阅读**这个README.md文件，了解比赛的背景、规则、以及Git的使用方法。
* 负责开发的人员应该**定期更新**项目wiki的**产品优化日志**中的内容，以便其他队员能够更好的了解项目进展。

##### Gitee的使用

> 以下这堆东西都是AI自动补全的，可能有误，具体流程可以参考[Gitee的帮助文档](https://gitee.com/help)。 ——胡延涛

1. 首先下载git。在[这里](https://git-scm.com/book/zh/v2/%E8%B5%B7%E6%AD%A5-%E5%AE%89%E8%A3%85-Git)下载安装git。
2. 注册Gitee账号。在[这里](https://gitee.com/)注册账号。
3. 配置PC端的Git。
   1. 打开Git Bash。
   2. 输入`git config --global user.name "你的用户名"`，然后按回车。
   3. 输入`git config --global user.email "你的邮箱"`，然后按回车。
   4. 为了方便，首先生成SSH密钥。在Git Bash中输入：`ssh-keygen -t rsa -C "your_email@example.com"`，然后按回车，将会生成一个SSH密钥。邮箱填你之前的。
   5. 然后，将SSH密钥添加到Gitee。Windows系统下，打开`C:\Users\你的用户名\.ssh\目录`，找到id_rsa.pub文件，复制里面的内容。
   6. 登录Gitee，点击右上角头像，选择“设置”，然后选择“SSH公钥”。
   7. 点击“添加SSH公钥”，将复制的公钥粘贴到“公钥”文本框中，点击“添加”。
   8. 最后，测试一下SSH连接。在Git Bash中输入：
   ```bash
   ssh -T git@gitee.com
   ```
   如果连接成功，会看到：`Welcome to Gitee.com, @你的用户名! You've successfully authenticated, but Gitee does not provide shell access.`。
4. 打开*邀请码链接*，点击“接受邀请”即可加入到项目中。不经过这一步是无法提交代码的。
5. 克隆项目到本地。找一个合适的文件夹，在此打开Git Bash，并在Git Bash中输入：
   ```bash
   git clone git@gitee.com:NETUW/project-vibrant-motion.git
   ```
   等待克隆完成。
6. 建议找一个支持Git的IDE，如Visual Studio Code，在IDE中打开克隆好的项目。
7. 在IDE中，按需修改项目中的文件，然后提交到远程仓库。对于VS Code，点击左下角的“源代码管理”按钮（旁边应该有一个main），然后点击“提交”按钮，输入提交信息，点击“提交并推送”按钮。
8. 等待提交完成。如有问题及时联系我。

##### Git提交规范

不这么做也可以，但规范可以明确每次提交做了什么。

* 每次提交都应该有提交信息，提交信息应该清晰地描述提交的内容。

* **feat** 增加新功能

* **fix** 修复BUG

* **docs** 文档更新

* **style** 代码格式化，不影响代码逻辑

* **refactor** 重构代码，不添加新功能或修复BUG

* **test** 测试用例，不影响代码逻辑

* **chore** 杂项，构建过程或辅助工具的变动，如依赖管理、构建脚本、文档生成等

* **merge** 分支合并

* **revert** 撤销提交

* **perf** 性能优化

* **ci** 持续集成相关

* **build** 打包相关

* **wip** 开发中

* **release** 发布版本