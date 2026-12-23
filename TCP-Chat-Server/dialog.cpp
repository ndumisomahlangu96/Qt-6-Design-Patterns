#include "dialog.h"
#include "ui_dialog.h"

Dialog::Dialog(QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::Dialog)
{
    ui->setupUi(this);
    init();
}

Dialog::~Dialog()
{
    delete ui;
}

void Dialog::on_pushButtonStart_clicked()
{
    quint16 port = static_cast<quint16>(ui->spinBoxPort->value());
    server.setMessage(ui->lineEditChat->text() + "\r\n");
    if(!server.listen(QHostAddress::Any, port))
    {
        QMessageBox::critical(this,"Error",server.errorString());
        return;
    }
    ui->labelStatus->setText("Listening...");
    enableButtons();
}


void Dialog::on_pushButtonStop_clicked()
{
    server.close();
    ui->labelStatus->setText("Closed");
    enableButtons();
}

void Dialog::next()
{
    int i = ui->stackedWidget->currentIndex();
    i++;
    if(i >= ui->stackedWidget->count())
    {
        i = ui->stackedWidget->count() - 1;
    }
    ui->stackedWidget->setCurrentIndex(i);
    enableButtons();
}

void Dialog::back()
{
    int i = ui->stackedWidget->currentIndex();
    i--;
    if(i < 0)
    {
        i = 0;
    }
    ui->stackedWidget->setCurrentIndex(i);
    enableButtons();
}

void Dialog::changed()
{
    ui->labelStatus->setText(QString("There are %0 clients connected.").arg(server.count()));
}

void Dialog::init()
{
    pushButtonNext = new QPushButton("Next", this);
    pushButtonBack = new QPushButton("Back", this);

    ui->buttonBox->addButton(pushButtonBack,QDialogButtonBox::ButtonRole::ActionRole);
    ui->buttonBox->addButton(pushButtonNext,QDialogButtonBox::ButtonRole::ActionRole);

    connect(pushButtonBack,&QPushButton::clicked,this,&Dialog::back);
    connect(pushButtonNext,&QPushButton::clicked,this,&Dialog::next);
    connect(&server, &Server::changed,this,&Dialog::changed);
    enableButtons();
}

void Dialog::enableButtons()
{
    ui->pushButtonStart->setEnabled(!server.isListening());
    ui->pushButtonStop->setEnabled(server.isListening());

    //Only one page
    if(ui->stackedWidget->count() <= 1)
    {
        pushButtonBack->setEnabled(false);
        pushButtonNext->setEnabled(false);
        return;
    }

    //First page
    if(ui->stackedWidget->currentIndex() == 0)
    {
        pushButtonBack->setEnabled(false);
        pushButtonNext->setEnabled(true);
        return;
    }

    //Last page
    if(ui->stackedWidget->currentIndex() >= ui->stackedWidget->count()- 1)
    {
        pushButtonBack->setEnabled(true);
        pushButtonNext->setEnabled(false);
        return;
    }
}

