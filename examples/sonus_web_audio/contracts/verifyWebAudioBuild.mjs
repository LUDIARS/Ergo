export default {
  post(result) {
    return result === true || "The Emscripten build of sonus_web_audio did not pass its checks";
  },
};
