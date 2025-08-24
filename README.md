# Project Vibrant Motion

#### 介绍
我们的比赛参赛项目仓库。目前只是存放文档，后续项目源码等也将存放于此。

#### 使用说明

目前文档存放在 /doc/复赛文档下。

* 参赛队员需要**仔细阅读**这个README.md文件，了解比赛的背景、规则、以及Git的使用方法。
* 负责开发的人员应该**定期更新**/doc/复赛文档/产品优化日志.md中的内容，以便其他队员能够更好的了解项目进展。

##### Gitee的使用

> 以下这堆东西都是AI自动补全的，可能有误，具体流程可以参考[Gitee的帮助文档](https://gitee.com/help)。 ——胡延涛

1. 首先下载git。在[这里](https://git-scm.com/book/zh/v2/%E8%B5%B7%E6%AD%A5-%E5%AE%89%E8%A3%85-Git)下载安装git。
2. 注册Gitee账号。在[这里](https://gitee.com/)注册账号。
3. 配置PC端的Git。
   1. 打开Git Bash。
   2. 为了方便，首先生成SSH密钥。在Git Bash中输入：`ssh-keygen -t rsa -C "your_email@example.com"`，然后按回车，将会生成一个SSH密钥。邮箱填你的。
   3. 然后，将SSH密钥添加到Gitee。Windows系统下，打开`C:\Users\你的用户名\.ssh\目录`，找到id_rsa.pub文件，复制里面的内容。
   4. 登录Gitee，点击右上角头像，选择“设置”，然后选择“SSH公钥”。
   5. 点击“添加SSH公钥”，将复制的公钥粘贴到“公钥”文本框中，点击“添加”。
   6. 最后，测试一下SSH连接。在Git Bash中输入：
   ```bash
   ssh -T git@gitee.com
   ```
   如果连接成功，会看到：`Welcome to Gitee.com, @你的用户名! You've successfully authenticated, but Gitee does not provide shell access.`。
4. 打开[https://gitee.com/NETUW/project-vibrant-motion/invite_link?invite=233cf469c680b155b2d81c5c06af56997734da8c21c39739e511b1509403e86e5165dca4544979485eff4acc9571c2252deb438a7165bb6e](这个链接)，这个链接是邀请码，点击“接受邀请”即可加入到项目中。不经过这一步是无法提交代码的。
5. 克隆项目到本地。找一个合适的文件夹，在此打开Git Bash，并在Git Bash中输入：
   ```bash
   git clone git@gitee.com:NETUW/project-vibrant-motion.git
   ```
   等待克隆完成。
6. 建议找一个支持Git的IDE，如Visual Studio Code，在IDE中打开克隆好的项目。
7. 在IDE中，按需修改项目中的文件，然后提交到远程仓库。对于VS Code，点击左下角的“源代码管理”按钮（旁边应该有一个main），然后点击“提交”按钮，输入提交信息，点击“提交并推送”按钮。
8. 等待提交完成。如有问题及时联系我。