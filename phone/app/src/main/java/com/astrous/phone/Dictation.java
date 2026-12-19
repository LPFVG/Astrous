package com.astrous.phone;

import android.content.Intent;
import android.os.Bundle;
import android.speech.RecognitionListener;
import android.speech.RecognizerIntent;
import android.speech.SpeechRecognizer;
import android.widget.EditText;
import android.widget.TextView;

import java.util.ArrayList;


final class Dictation {
    private final VoiceView orb;
    private final TextView status, hint;
    private final EditText input;
    private SpeechRecognizer recognizer;
    private boolean listening;
    private final Runnable timeout = () -> finish("没有收到语音，请重试");

    Dictation(VoiceView orb, TextView status, TextView hint, EditText input) {
        this.orb = orb;
        this.status = status;
        this.hint = hint;
        this.input = input;
    }

    boolean active() { return recognizer != null; }

    void cancel() {
        if (active()) finish(orb.getContext().getString(R.string.example));
    }

    void finish(String message) {
        orb.removeCallbacks(timeout);
        if (active()) {
            SpeechRecognizer session = recognizer;
            recognizer = null;
            session.cancel();
            session.destroy();
        }
        listening = false;
        orb.listen(false);
        status.setText(R.string.ready);
        hint.setText(message);
    }

    void toggle() {
        if (active()) {
            if (!listening) cancel();
            else {
                recognizer.stopListening();
                processing();
            }
            return;
        }
        status.setText("准备聆听");
        hint.setText("再次轻触取消");
        try {
            recognizer = SpeechRecognizer.createSpeechRecognizer(orb.getContext());
            recognizer.setRecognitionListener(new Listener(recognizer));
            Intent request = new Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH)
                    .putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL, RecognizerIntent.LANGUAGE_MODEL_FREE_FORM)
                    .putExtra(RecognizerIntent.EXTRA_LANGUAGE, "zh-CN")
                    .putExtra(RecognizerIntent.EXTRA_PARTIAL_RESULTS, true);
            orb.postDelayed(timeout, 30000);
            recognizer.startListening(request);
        } catch (RuntimeException e) {
            finish("无法启动语音识别，请键盘输入");
        }
    }

    private void processing() {
        listening = false;
        orb.listen(false);
        orb.setContentDescription("取消语音识别");
        status.setText("正在识别");
        orb.removeCallbacks(timeout);
        orb.postDelayed(timeout, 8000);
    }

    private static String transcript(Bundle data) {
        ArrayList<String> lines = data == null ? null : data.getStringArrayList(SpeechRecognizer.RESULTS_RECOGNITION);
        return lines == null || lines.isEmpty() ? "" : lines.get(0).trim();
    }

    private final class Listener implements RecognitionListener {
        private final SpeechRecognizer session;
        Listener(SpeechRecognizer session) { this.session = session; }

        @Override public void onReadyForSpeech(Bundle params) {
            if (recognizer != session) return;
            listening = true;
            orb.listen(true);
            status.setText("正在聆听");
            hint.setText(R.string.example);
        }
        @Override public void onRmsChanged(float db) {
            if (recognizer == session && listening) orb.volume(db);
        }
        @Override public void onEndOfSpeech() {
            if (recognizer == session) processing();
        }
        @Override public void onPartialResults(Bundle data) {
            String text = transcript(data);
            if (recognizer == session && !text.isEmpty()) hint.setText(orb.getContext().getString(R.string.transcript, text));
        }
        @Override public void onResults(Bundle data) {
            if (recognizer != session) return;
            String text = transcript(data);
            if (text.isEmpty()) {
                finish("没有听清，请再试一次");
                return;
            }
            input.append(text);
            input.setSelection(input.length());
            finish("请确认文字后发送");
        }
        @Override public void onError(int error) {
            if (recognizer != session) return;
            finish(switch (error) {
                case SpeechRecognizer.ERROR_AUDIO, SpeechRecognizer.ERROR_INSUFFICIENT_PERMISSIONS -> "请检查麦克风权限";
                case SpeechRecognizer.ERROR_NO_MATCH, SpeechRecognizer.ERROR_SPEECH_TIMEOUT -> "没有听清，请再试一次";
                case SpeechRecognizer.ERROR_NETWORK, SpeechRecognizer.ERROR_NETWORK_TIMEOUT -> "请检查网络或使用键盘输入";
                default -> "语音暂不可用，请键盘输入";
            });
        }
        @Override public void onBeginningOfSpeech() {}
        @Override public void onBufferReceived(byte[] buffer) {}
        @Override public void onEvent(int type, Bundle data) {}
    }
}
